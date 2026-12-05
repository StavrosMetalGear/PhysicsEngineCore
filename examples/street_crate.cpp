#include "examples/street_crate.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace street_crate {

using namespace physics::experimental;

street_demo::Camera startCamera() { return street_demo::lookAt(startCameraEye, startCameraTarget); }

street_demo::Matrix4 poseMatrix(const std::array<float, 4>& orientation, const street_demo::Vec3& position)
{
	const double w = orientation[0], x = orientation[1], y = orientation[2], z = orientation[3];
	// Rotation R (body to world) of the quaternion; column c of R is the image of local axis c.
	const double r00 = 1.0 - 2.0 * (y * y + z * z), r01 = 2.0 * (x * y - w * z), r02 = 2.0 * (x * z + w * y);
	const double r10 = 2.0 * (x * y + w * z), r11 = 1.0 - 2.0 * (x * x + z * z), r12 = 2.0 * (y * z - w * x);
	const double r20 = 2.0 * (x * z - w * y), r21 = 2.0 * (y * z + w * x), r22 = 1.0 - 2.0 * (x * x + y * y);
	return {r00, r10, r20, 0.0, r01, r11, r21, 0.0, r02, r12, r22, 0.0, position[0], position[1], position[2], 1.0};
}

std::array<double, 4> nlerp(const std::array<float, 4>& a, const std::array<float, 4>& b, double alpha)
{
	double dot = 0.0;
	for (std::size_t i = 0; i < 4; ++i) dot += static_cast<double>(a[i]) * b[i];
	const double sign = dot < 0.0 ? -1.0 : 1.0;
	std::array<double, 4> q{};
	double length = 0.0;
	for (std::size_t i = 0; i < 4; ++i) {
		q[i] = (1.0 - alpha) * a[i] + alpha * sign * b[i];
		length += q[i] * q[i];
	}
	length = std::sqrt(length);
	if (!(length > 0.0)) return {static_cast<double>(a[0]), a[1], a[2], a[3]};
	for (double& value : q) value /= length;
	return q;
}

const char* shotName(Shot shot)
{
	switch (shot) {
	case Shot::Center: return "center";
	case Shot::OffCenter: return "off-center";
	case Shot::Free: return "free";
	case Shot::None: break;
	}
	return "none";
}

CrateScene::CrateScene(street_asset::StreetAsset asset) : asset_(std::move(asset)) {}

bool CrateScene::reset(std::string& error)
{
	world_.reset();
	crateId_ = invalidBodyId;
	projectiles_.clear();
	lastShot_ = Shot::None;
	error.clear();
	if (asset_.collisionBoxes.empty()) {
		error = "street asset has no collision boxes";
		return false;
	}
	auto world = std::make_unique<SimulationWorld>(worldCapacity(), fixedStepSeconds, gravity, contactIterations,
		restitution, bounceThreshold, SleepConfiguration{}, BroadphaseConfiguration{}, FloorConfiguration{});
	for (const auto& box : asset_.collisionBoxes) {
		if (world->addStaticBox(box.box) == invalidBodyId) {
			error = "could not add collision box " + box.name;
			return false;
		}
	}
	DynamicBoxBody body{};
	body.position = crateCenter;
	body.orientation = {1.0f, 0.0f, 0.0f, 0.0f};
	body.velocity = {0.0f, 0.0f, 0.0f};
	body.angularVelocity = {0.0f, 0.0f, 0.0f};
	body.halfExtents = {crateHalfExtent, crateHalfExtent, crateHalfExtent};
	body.mass = crateMass;
	const BodyId id = world->addDynamicBox(body);
	if (id == invalidBodyId) {
		error = "could not add the crate";
		return false;
	}
	crateId_ = id;
	world_ = std::move(world);
	return true;
}

LaunchResult CrateScene::fireCenter(BodyId* launched)
{
	return launchFrom(startCamera(), 0.0, Shot::Center, launched);
}

LaunchResult CrateScene::fireOffCenter(double lateralOffset, BodyId* launched)
{
	return launchFrom(startCamera(), lateralOffset, Shot::OffCenter, launched);
}

LaunchResult CrateScene::launch(const street_demo::Camera& camera, BodyId* launched)
{
	return launchFrom(camera, 0.0, Shot::Free, launched);
}

LaunchResult CrateScene::launchFrom(const street_demo::Camera& camera, double lateralOffset, Shot label, BodyId* launched)
{
	if (launched) *launched = invalidBodyId;
	if (!world_) return LaunchResult::Failed;
	const street_demo::Vec3 forward = street_demo::forwardOf(camera);
	const street_demo::Vec3 right = street_demo::rightOf(camera);
	std::array<float, 3> start{};
	std::array<float, 3> velocity{};
	for (std::size_t axis = 0; axis < 3; ++axis) {
		// + 0.0f turns a negative zero into +0 so bitwise comparisons are stable.
		start[axis] = static_cast<float>(camera.eye[axis] + forward[axis] * launchDistance + right[axis] * lateralOffset) + 0.0f;
		velocity[axis] = static_cast<float>(forward[axis] * projectileSpeed) + 0.0f;
	}
	if (!std::isfinite(start[0]) || !std::isfinite(start[1]) || !std::isfinite(start[2])) return LaunchResult::Blocked;
	// Projectile bound first: the oldest projectile is removed before the new one is checked and added.
	while (projectiles_.size() >= maxProjectiles) {
		if (!world_->removeSphere(projectiles_.front())) return LaunchResult::Failed;
		projectiles_.pop_front();
	}
	std::size_t matches = 0;
	if (!world_->querySphere(start, projectileRadius, nullptr, 0, matches)) return LaunchResult::Failed;
	if (matches != 0) return LaunchResult::Blocked;
	if (!world_->queryBoxesSphere(start, projectileRadius, nullptr, 0, matches)) return LaunchResult::Failed;
	if (matches != 0) return LaunchResult::Blocked;
	if (start[1] < projectileRadius) return LaunchResult::Blocked; // below the floor
	// The world has no crate query in M4a: refuse conservatively within the crate's bounding sphere.
	DynamicBoxBody crateBody{};
	if (!world_->getDynamicBox(crateId_, crateBody)) return LaunchResult::Failed;
	double distanceSquared = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double d = static_cast<double>(start[axis]) - crateBody.position[axis];
		distanceSquared += d * d;
	}
	const double reach = static_cast<double>(projectileRadius) + crateHalfExtent * std::sqrt(3.0);
	if (distanceSquared <= reach * reach) return LaunchResult::Blocked;
	SphereBody body{start, velocity, projectileRadius};
	body.mass = projectileMass;
	const BodyId id = world_->addSphere(body);
	if (id == invalidBodyId) return LaunchResult::Failed;
	projectiles_.push_back(id);
	lastShot_ = label;
	if (launched) *launched = id;
	return LaunchResult::Launched;
}

bool CrateScene::step()
{
	if (!world_ || !world_->step()) return false;
	const double limit = static_cast<double>(cullDistance) * cullDistance;
	for (auto it = projectiles_.begin(); it != projectiles_.end();) {
		SphereBody body{};
		if (!world_->getSphere(*it, body)) return false;
		const double x = body.position[0];
		const double z = body.position[2];
		if (x * x + z * z > limit) {
			if (!world_->removeSphere(*it)) return false;
			it = projectiles_.erase(it);
		} else {
			++it;
		}
	}
	return true;
}

bool CrateScene::crate(DynamicBoxBody& body) const
{
	return world_ && world_->getDynamicBox(crateId_, body);
}

bool CrateScene::projectiles(std::vector<SphereSnapshot>& out) const
{
	out.clear();
	if (!world_) return false;
	std::size_t total = 0;
	if (!world_->copySpheres(nullptr, 0, total)) return false;
	out.resize(total);
	if (!world_->copySpheres(out.data(), out.size(), total) || total != out.size()) return false;
	return true;
}

}
