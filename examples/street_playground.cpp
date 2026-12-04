#include "examples/street_playground.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace street_playground {

using namespace physics::experimental;

street_demo::Camera startCamera() { return street_demo::lookAt(startCameraEye, startCameraTarget); }

float clampLaunchSpeed(float speed)
{
	if (!(speed >= launchSpeedMin)) return launchSpeedMin; // also maps NaN to the minimum
	return (std::min)(speed, launchSpeedMax);
}

std::array<std::array<float, 3>, groupSize> groupPositions()
{
	std::array<std::array<float, 3>, groupSize> positions{};
	const double rowStep = static_cast<double>(groupSpacing) * std::sqrt(3.0) / 2.0;
	std::size_t index = 0;
	for (std::size_t row = 0; row < groupRows; ++row) {
		for (std::size_t column = 0; column <= row; ++column) {
			const double x = groupApexX + (static_cast<double>(column) - static_cast<double>(row) / 2.0) * groupSpacing;
			const double z = groupApexZ - static_cast<double>(row) * rowStep;
			// + 0.0f turns a negative zero into +0 so bitwise comparisons are stable.
			positions[index++] = {static_cast<float>(x) + 0.0f, groupRestY, static_cast<float>(z) + 0.0f};
		}
	}
	return positions;
}

Playground::Playground(street_asset::StreetAsset asset) : asset_(std::move(asset)) {}

bool Playground::reset(std::string& error)
{
	world_.reset();
	boxIds_.clear();
	groupIds_.clear();
	projectiles_.clear();
	records_.clear();
	shots_ = 0;
	error.clear();
	if (asset_.collisionBoxes.empty()) {
		error = "street asset has no collision boxes";
		return false;
	}
	auto world = std::make_unique<SimulationWorld>(worldCapacity(), fixedStepSeconds, gravity, contactIterations,
		restitution, bounceThreshold, SleepConfiguration{true, sleepSpeedThreshold, sleepRequiredSteps},
		BroadphaseConfiguration{}, FloorConfiguration{});
	for (const auto& box : asset_.collisionBoxes) {
		const BodyId id = world->addStaticBox(box.box);
		if (id == invalidBodyId) {
			error = "could not add collision box " + box.name;
			return false;
		}
		boxIds_.push_back(id);
	}
	const auto positions = groupPositions();
	for (std::size_t index = 0; index < groupSize; ++index) {
		SphereBody body{positions[index], {0.0f, 0.0f, 0.0f}, sphereRadius};
		body.mass = groupMass;
		const BodyId id = world->addSphere(body);
		if (id == invalidBodyId) {
			error = "could not add group sphere";
			boxIds_.clear();
			groupIds_.clear();
			records_.clear();
			return false;
		}
		groupIds_.push_back(id);
		records_.push_back({id, Role::Group, index});
	}
	for (unsigned int settle = 0;; ++settle) {
		bool allSleeping = true;
		for (const BodyId id : groupIds_) {
			bool sleeping = false;
			if (!world->isSphereSleeping(id, sleeping)) {
				error = "group sphere missing while settling";
				allSleeping = false;
				settle = maxSettleSteps;
				break;
			}
			allSleeping = allSleeping && sleeping;
		}
		if (allSleeping) break;
		if (settle >= maxSettleSteps || !world->step()) {
			if (error.empty()) error = "group did not fall asleep within the settle step limit";
			boxIds_.clear();
			groupIds_.clear();
			records_.clear();
			return false;
		}
	}
	world_ = std::move(world);
	error.clear();
	return true;
}

bool Playground::removeSphereRecord(BodyId id)
{
	if (!world_->removeSphere(id)) return false;
	records_.erase(std::remove_if(records_.begin(), records_.end(), [id](const Record& r) { return r.id == id; }),
		records_.end());
	projectiles_.erase(std::remove(projectiles_.begin(), projectiles_.end(), id), projectiles_.end());
	return true;
}

LaunchResult Playground::launch(const street_demo::Camera& camera, float speed, BodyId* launched)
{
	if (launched) *launched = invalidBodyId;
	if (!world_) return LaunchResult::Failed;
	const street_demo::Vec3 forward = street_demo::forwardOf(camera);
	std::array<float, 3> start{};
	std::array<float, 3> velocity{};
	const double clamped = clampLaunchSpeed(speed);
	for (std::size_t axis = 0; axis < 3; ++axis) {
		start[axis] = static_cast<float>(camera.eye[axis] + forward[axis] * launchDistance) + 0.0f;
		velocity[axis] = static_cast<float>(forward[axis] * clamped) + 0.0f;
	}
	if (!std::isfinite(start[0]) || !std::isfinite(start[1]) || !std::isfinite(start[2])) return LaunchResult::Blocked;
	if (start[1] > maxLaunchHeight) return LaunchResult::TooHigh;
	// Projectile bound first: the oldest projectile is removed before the new one is checked and added.
	while (projectiles_.size() >= maxProjectiles) {
		if (!removeSphereRecord(projectiles_.front())) return LaunchResult::Failed;
	}
	std::size_t matches = 0;
	if (!world_->querySphere(start, sphereRadius, nullptr, 0, matches)) return LaunchResult::Failed;
	if (matches != 0) return LaunchResult::Blocked;
	if (!world_->queryBoxesSphere(start, sphereRadius, nullptr, 0, matches)) return LaunchResult::Failed;
	if (matches != 0) return LaunchResult::Blocked;
	if (start[1] < sphereRadius) return LaunchResult::Blocked; // below the floor
	SphereBody body{start, velocity, sphereRadius};
	body.mass = projectileMass;
	const BodyId id = world_->addSphere(body);
	if (id == invalidBodyId) return LaunchResult::Failed;
	projectiles_.push_back(id);
	records_.push_back({id, Role::Projectile, projectileColorIndex});
	++shots_;
	if (launched) *launched = id;
	return LaunchResult::Launched;
}

bool Playground::step()
{
	if (!world_ || !world_->step()) return false;
	std::vector<SphereSnapshot> spheres(records_.size());
	std::size_t total = 0;
	if (!world_->copySpheres(spheres.data(), spheres.size(), total) || total != spheres.size()) return false;
	const double limit = static_cast<double>(cullDistance) * cullDistance;
	for (const SphereSnapshot& sphere : spheres) {
		const double x = sphere.body.position[0];
		const double z = sphere.body.position[2];
		if (x * x + z * z > limit && !removeSphereRecord(sphere.id)) return false;
	}
	return true;
}

bool Playground::bodies(std::vector<BodyView>& out) const
{
	out.clear();
	if (!world_) return false;
	std::vector<SphereSnapshot> spheres(records_.size());
	std::size_t total = 0;
	if (!world_->copySpheres(spheres.data(), spheres.size(), total) || total != spheres.size()) return false;
	for (std::size_t index = 0; index < spheres.size(); ++index) {
		const Record& record = records_[index];
		bool sleeping = false;
		if (record.id != spheres[index].id || !world_->isSphereSleeping(record.id, sleeping)) return false;
		out.push_back({record.id, record.role, record.colorIndex, sleeping, spheres[index].body});
	}
	return true;
}

}
