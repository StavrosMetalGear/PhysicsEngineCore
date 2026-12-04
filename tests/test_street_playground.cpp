#include "examples/street_playground.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

// Phase 23 Milestone M1b: the collision playground scene (examples/street_playground.h, used by
// examples/street_demo.cpp --playground) on the committed street asset. Runs the same reset and
// launch calls as the demo and observes only through the street_playground API and SimulationWorld
// queries: the group rests asleep on COL_Road, the first launch from the starting camera at the
// default speed transfers motion to a resting target, wakes the group and reaches COL_Building,
// the stability guidance holds, the outcome repeats after reset (same build and machine only), and
// the projectile bound, culling and speed clamping hold. No friction, damping or rotation exists in
// the engine; nothing here adds them.

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

#ifndef STREET_SEGMENT_GLB_PATH
#error "STREET_SEGMENT_GLB_PATH must be defined by the build"
#endif

using namespace physics::experimental;
using namespace street_playground;

namespace {

constexpr double dt = 1.0 / 60.0;
constexpr double contactMargin = 1.01; // same touch margin as examples/street_demo.cpp
constexpr double maxStepDisplacement = 0.5; // smallest radius (PHASE17_DESIGN.md stability guidance)
constexpr std::size_t transferSteps = 360; // 6 s after the launch
constexpr std::size_t hashSteps = 360;

bool touchesBox(const SimulationWorld& world, const std::array<float, 3>& center, BodyId box)
{
	std::array<BodyId, 8> ids{};
	std::size_t total = 0;
	if (!world.queryBoxesSphere(center, static_cast<float>(sphereRadius * contactMargin), ids.data(), ids.size(), total)) return false;
	for (std::size_t i = 0; i < total && i < ids.size(); ++i) if (ids[i] == box) return true;
	return false;
}

double horizontalSpeedAlong(const std::array<float, 3>& v, const std::array<double, 2>& direction)
{
	return v[0] * direction[0] + v[2] * direction[1];
}

std::vector<SphereSnapshot> spheresOf(const SimulationWorld& world)
{
	std::size_t total = 0;
	world.copySpheres(nullptr, 0, total);
	std::vector<SphereSnapshot> spheres(total);
	world.copySpheres(spheres.data(), spheres.size(), total);
	return spheres;
}

// Every sphere's |v| * dt is within the stability guidance; returns the largest |v| seen.
bool stable(const SimulationWorld& world, double& largestSpeed)
{
	for (const SphereSnapshot& s : spheresOf(world)) {
		const double speed = std::sqrt(static_cast<double>(s.body.velocity[0]) * s.body.velocity[0] +
			static_cast<double>(s.body.velocity[1]) * s.body.velocity[1] + static_cast<double>(s.body.velocity[2]) * s.body.velocity[2]);
		if (speed > largestSpeed) largestSpeed = speed;
		if (!(speed * dt <= maxStepDisplacement)) return false;
	}
	return true;
}

// One playground step plus the stability check, used by every scenario in this test.
double largestSpeedSeen = 0.0;
bool checkedStep(Playground& playground, std::string& why)
{
	if (!playground.step()) {
		why = "step() returned false";
		return false;
	}
	if (!stable(playground.world(), largestSpeedSeen)) {
		why = "a sphere exceeded |v| * dt <= 0.5 m";
		return false;
	}
	return true;
}

void fnv(std::uint64_t& hash, const void* data, std::size_t size)
{
	const auto* bytes = static_cast<const unsigned char*>(data);
	for (std::size_t i = 0; i < size; ++i) {
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
}

std::uint64_t stateHash(const SimulationWorld& world)
{
	std::uint64_t hash = 14695981039346656037ull;
	for (const SphereSnapshot& s : spheresOf(world)) {
		fnv(hash, &s.id, sizeof(s.id));
		for (float value : s.body.position) { std::uint32_t bits; std::memcpy(&bits, &value, 4); fnv(hash, &bits, 4); }
		for (float value : s.body.velocity) { std::uint32_t bits; std::memcpy(&bits, &value, 4); fnv(hash, &bits, 4); }
		bool sleeping = false;
		world.isSphereSleeping(s.id, sleeping);
		const unsigned char flag = sleeping ? 1 : 0;
		fnv(hash, &flag, 1);
	}
	return hash;
}

// Launch, then hashSteps steps; hashes[i] is the state after step i + 1.
bool launchAndHash(Playground& playground, const street_demo::Camera& camera, float speed,
	std::vector<std::uint64_t>& hashes, std::string& why)
{
	hashes.clear();
	if (playground.launch(camera, speed) != LaunchResult::Launched) {
		why = "launch was not accepted";
		return false;
	}
	for (std::size_t i = 0; i < hashSteps; ++i) {
		if (!checkedStep(playground, why)) return false;
		hashes.push_back(stateHash(playground.world()));
	}
	return true;
}

std::size_t firstDifference(const std::vector<std::uint64_t>& a, const std::vector<std::uint64_t>& b)
{
	for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) if (a[i] != b[i]) return i;
	return a.size() == b.size() ? a.size() : (std::min)(a.size(), b.size());
}

}

int main()
{
	street_asset::StreetAsset asset;
	std::string error;
	CHECK(street_asset::loadStreetAssetFile(STREET_SEGMENT_GLB_PATH, asset, error), "load street asset: " << error);
	std::size_t roadIndex = asset.collisionBoxes.size();
	std::size_t buildingIndex = asset.collisionBoxes.size();
	for (std::size_t i = 0; i < asset.collisionBoxes.size(); ++i) {
		if (asset.collisionBoxes[i].name == "COL_Road") roadIndex = i;
		if (asset.collisionBoxes[i].name == "COL_Building") buildingIndex = i;
	}
	CHECK(roadIndex < asset.collisionBoxes.size() && buildingIndex < asset.collisionBoxes.size(), "asset has COL_Road and COL_Building");

	Playground playground(asset);
	CHECK(playground.reset(error), "reset: " << error);
	const BodyId road = playground.boxIds()[roadIndex];
	const BodyId building = playground.boxIds()[buildingIndex];
	const SimulationWorld* world = &playground.world();

	// World settings follow the documented constants.
	{
		const WorldConfiguration config = world->configuration();
		CHECK(config.capacity == asset.collisionBoxes.size() + groupSize + maxProjectiles, "capacity = boxes + group + maxProjectiles");
		CHECK(config.floor.enabled && config.sleep.enabled && !config.broadphase.enabled, "floor on, sleeping on, brute force");
		CHECK(config.fixedStepSeconds == fixedStepSeconds && config.contactIterations == contactIterations &&
			config.restitution == restitution && config.bounceThreshold == bounceThreshold, "world uses the playground constants");
	}

	// Resting start.
	{
		CHECK(groupSize >= 8 && playground.groupIds().size() == groupSize, "group has at least 8 spheres");
		for (const BodyId id : playground.groupIds()) {
			SphereBody body{};
			bool sleeping = false;
			CHECK(world->getSphere(id, body) && world->isSphereSleeping(id, sleeping), "group sphere exists");
			CHECK(touchesBox(*world, body.position, road), "group sphere " << id << " touches COL_Road");
			CHECK(std::fabs(body.position[1] - 1.5) <= 1e-3, "group sphere " << id << " rests at y = 1.5 (y = " << body.position[1] << ")");
			CHECK(body.velocity[0] == 0.0f && body.velocity[1] == 0.0f && body.velocity[2] == 0.0f, "group sphere " << id << " has zero velocity");
			CHECK(sleeping, "group sphere " << id << " is asleep after reset");
		}
		std::size_t pairs = 0;
		CHECK(world->querySpherePairs(nullptr, 0, pairs) && pairs == 0, "no two spheres overlap after reset");
		const auto initial = groupPositions();
		double smallestGap = std::numeric_limits<double>::infinity();
		for (std::size_t i = 0; i < groupSize; ++i) {
			CHECK(std::fabs(initial[i][1] - 1.5f) == 0.0f, "group starts at rest height 1.5");
			for (std::size_t j = i + 1; j < groupSize; ++j) {
				double d2 = 0.0;
				for (std::size_t a = 0; a < 3; ++a) d2 += (static_cast<double>(initial[i][a]) - initial[j][a]) * (static_cast<double>(initial[i][a]) - initial[j][a]);
				smallestGap = (std::min)(smallestGap, std::sqrt(d2) - 2.0 * sphereRadius);
			}
		}
		CHECK(smallestGap >= 0.01, "neighbouring group spheres start at least 0.01 m apart (gap " << smallestGap << ")");
		std::cout << "resting start: " << groupSize << " spheres asleep on COL_Road, smallest gap " << smallestGap << " m\n";
	}

	// Transfer of motion: starting camera, default speed.
	{
		const street_demo::Camera camera = startCamera();
		const street_demo::Vec3 forward = street_demo::forwardOf(camera);
		const double horizontal = std::sqrt(forward[0] * forward[0] + forward[2] * forward[2]);
		CHECK(horizontal > 0.1, "starting camera is not looking straight down");
		const std::array<double, 2> shot{forward[0] / horizontal, forward[2] / horizontal};
		BodyId projectile = invalidBodyId;
		CHECK(playground.launch(camera, launchSpeedDefault, &projectile) == LaunchResult::Launched, "first launch accepted");
		CHECK(playground.shotsSinceReset() == 1 && playground.projectileIds().size() == 1, "one projectile after the first launch");

		struct GroupState { bool sleeping; std::array<float, 3> velocity; };
		std::vector<GroupState> before(groupSize);
		SphereBody projectileBefore{};
		BodyId target = invalidBodyId;
		std::size_t contactStep = 0;
		std::size_t maxWoken = 0;
		std::size_t buildingStep = 0;
		double targetSpeedAfter = 0.0;
		bool targetMovedForward = false;
		bool projectileSlowed = false;
		double projectileAlongBefore = 0.0;
		for (std::size_t stepIndex = 1; stepIndex <= transferSteps; ++stepIndex) {
			for (std::size_t g = 0; g < groupSize; ++g) {
				SphereBody body{};
				const BodyId id = playground.groupIds()[g];
				before[g] = {false, {0.0f, 0.0f, 0.0f}};
				if (world->getSphere(id, body)) {
					world->isSphereSleeping(id, before[g].sleeping);
					before[g].velocity = body.velocity;
				}
			}
			const bool projectileExisted = world->getSphere(projectile, projectileBefore);
			CHECK(checkedStep(playground, error), "transfer step " << stepIndex << ": " << error);

			if (target == invalidBodyId && projectileExisted) {
				SphereBody now{};
				CHECK(world->getSphere(projectile, now), "projectile still exists before the first contact");
				std::array<BodyId, 16> hits{};
				std::size_t total = 0;
				CHECK(world->querySphere(now.position, static_cast<float>(sphereRadius * contactMargin), hits.data(), hits.size(), total, projectile),
					"query around the projectile");
				for (std::size_t h = 0; h < total && h < hits.size() && target == invalidBodyId; ++h) {
					for (std::size_t g = 0; g < groupSize; ++g) {
						if (playground.groupIds()[g] != hits[h]) continue;
						target = hits[h];
						contactStep = stepIndex;
						CHECK(before[g].sleeping && before[g].velocity[0] == 0.0f && before[g].velocity[1] == 0.0f && before[g].velocity[2] == 0.0f,
							"(b) target was asleep with zero velocity at the step before contact");
						projectileAlongBefore = horizontalSpeedAlong(projectileBefore.velocity, shot);
						const double projectileAlongAfter = horizontalSpeedAlong(now.velocity, shot);
						projectileSlowed = projectileAlongAfter < projectileAlongBefore;
						std::cout << "contact step " << contactStep << " (" << contactStep * dt << " s): target " << target
							<< ", projectile speed along shot " << projectileAlongBefore << " -> " << projectileAlongAfter << " m/s\n";
						break;
					}
				}
			}
			if (target != invalidBodyId && stepIndex <= contactStep + 10) {
				SphereBody body{};
				if (world->getSphere(target, body)) {
					const double hs = std::sqrt(static_cast<double>(body.velocity[0]) * body.velocity[0] + static_cast<double>(body.velocity[2]) * body.velocity[2]);
					if (hs >= 1.0 && horizontalSpeedAlong(body.velocity, shot) > 0.0) {
						targetMovedForward = true;
						targetSpeedAfter = (std::max)(targetSpeedAfter, hs); // largest within the 10-step window
					}
				}
			}
			std::size_t woken = 0;
			for (const BodyId id : playground.groupIds()) {
				bool sleeping = true;
				if (!world->isSphereSleeping(id, sleeping) || !sleeping) ++woken; // a culled sphere had woken before leaving
			}
			maxWoken = (std::max)(maxWoken, woken);
			if (buildingStep == 0) {
				for (const SphereSnapshot& s : spheresOf(*world)) {
					if (touchesBox(*world, s.body.position, building)) {
						buildingStep = stepIndex;
						std::cout << "building contact step " << buildingStep << " (" << buildingStep * dt << " s) by sphere " << s.id
							<< " at (" << s.body.position[0] << ", " << s.body.position[1] << ", " << s.body.position[2] << ")\n";
						break;
					}
				}
			}
		}
		CHECK(target != invalidBodyId, "(a) the projectile touches a group sphere");
		CHECK(contactStep <= 120, "(a) first contact within 2 s (step " << contactStep << ")");
		CHECK(targetMovedForward, "(c) target horizontal speed >= 1 m/s along the shot within 10 steps");
		CHECK(projectileSlowed, "(c) projectile speed along the shot decreased at contact");
		CHECK(maxWoken * 2 >= groupSize, "(d) at least half of the group woke (" << maxWoken << " of " << groupSize << ")");
		CHECK(buildingStep != 0, "(e) a sphere touches COL_Building within 6 s");
		std::cout << "target horizontal speed after impact " << targetSpeedAfter << " m/s; woken " << maxWoken << " of " << groupSize
			<< "; spheres left " << spheresOf(*world).size() << "\n";
	}

	// Stability at the maximum speed: starting camera, pitched fully down and fully up.
	{
		const street_demo::Camera start = startCamera();
		street_demo::Camera down = start;
		down.pitch = street_demo::clampPitch(-10.0);
		street_demo::Camera up = start;
		up.pitch = street_demo::clampPitch(10.0);
		const street_demo::Camera cameras[] = {start, down, up};
		const char* names[] = {"start", "pitched down", "pitched up"};
		for (std::size_t c = 0; c < 3; ++c) {
			CHECK(playground.reset(error), "reset: " << error);
			world = &playground.world();
			double largest = 0.0;
			CHECK(playground.launch(cameras[c], launchSpeedMax) == LaunchResult::Launched, "max-speed launch (" << names[c] << ")");
			for (std::size_t i = 0; i < 600; ++i) {
				CHECK(checkedStep(playground, error), "max-speed " << names[c] << " step " << i + 1 << ": " << error);
				stable(*world, largest);
			}
			std::cout << "max speed " << launchSpeedMax << " m/s, " << names[c] << " camera: largest |v| " << largest
				<< " m/s, largest |v| * dt " << largest * dt << " m\n";
		}
	}

	// Same-build repeatability (FNV-1a over position, velocity and sleeping flag, copySpheres order).
	{
		std::cout << "repeatability: same-build, same-machine check only (no cross-platform claim)\n";
		std::vector<std::uint64_t> first, afterReset, afterIdle, afterOthers;
		CHECK(playground.reset(error), "reset: " << error);
		CHECK(launchAndHash(playground, startCamera(), launchSpeedDefault, first, error), "run 1: " << error);
		CHECK(playground.reset(error), "reset: " << error);
		CHECK(launchAndHash(playground, startCamera(), launchSpeedDefault, afterReset, error), "run 2: " << error);
		CHECK(playground.reset(error), "reset: " << error);
		for (std::size_t i = 0; i < 300; ++i) CHECK(checkedStep(playground, error), "idle step: " << error);
		CHECK(launchAndHash(playground, startCamera(), launchSpeedDefault, afterIdle, error), "run 3: " << error);
		CHECK(playground.reset(error), "reset: " << error);
		{
			street_demo::Camera other = startCamera();
			const float speeds[] = {launchSpeedMin, launchSpeedMax, 10.0f, 17.0f};
			for (std::size_t i = 0; i < 4; ++i) {
				other.yaw = startCamera().yaw + 0.15 * (static_cast<double>(i) - 1.5);
				other.eye[0] = startCameraEye[0] + static_cast<double>(i) - 1.5;
				CHECK(playground.launch(other, speeds[i]) == LaunchResult::Launched, "other launch " << i);
				for (std::size_t s = 0; s < 45; ++s) CHECK(checkedStep(playground, error), "other launch step: " << error);
			}
		}
		CHECK(playground.reset(error), "reset: " << error);
		CHECK(launchAndHash(playground, startCamera(), launchSpeedDefault, afterOthers, error), "run 4: " << error);
		CHECK(first == afterReset, "run after reset repeats run 1 (first difference at step " << firstDifference(first, afterReset) + 1 << ")");
		CHECK(first == afterIdle, "run after 300 idle steps repeats run 1 (first difference at step " << firstDifference(first, afterIdle) + 1 << ")");
		CHECK(first == afterOthers, "run after other launches and reset repeats run 1 (first difference at step " << firstDifference(first, afterOthers) + 1 << ")");
		std::cout << "repeatability: 4 runs x " << hashSteps << " step hashes identical; final hash " << std::hex << first.back() << std::dec << "\n";
	}

	// Bounds: projectile limit (oldest first), culling, speed clamping, refused launches.
	{
		CHECK(playground.reset(error), "reset: " << error);
		world = &playground.world();
		// From the starting eye facing away from the scene (+Z) at the minimum speed, so a sphere
		// rebounding from the group (restitution 0.8) cannot occupy the start point and no projectile
		// reaches the cull distance during this loop (10 steps between launches).
		const street_demo::Camera away = street_demo::lookAt(startCameraEye, {startCameraEye[0], startCameraEye[1], startCameraEye[2] + 10.0});
		std::vector<BodyId> launched;
		for (std::size_t i = 0; i < maxProjectiles + 3; ++i) {
			BodyId id = invalidBodyId;
			const LaunchResult result = playground.launch(away, launchSpeedMin, &id);
			CHECK(result == LaunchResult::Launched, "bounded launch " << i + 1 << " accepted (result " << static_cast<int>(result) << ")");
			launched.push_back(id);
			CHECK(playground.projectileIds().size() == (std::min)(i + 1, maxProjectiles), "at most maxProjectiles projectiles");
			if (i >= maxProjectiles) {
				SphereBody body{};
				CHECK(!world->getSphere(launched[i - maxProjectiles], body), "oldest projectile removed at launch " << i + 1);
				CHECK(playground.projectileIds().front() == launched[i - maxProjectiles + 1], "remaining oldest is the next launched");
			}
			CHECK(playground.projectileIds().back() == id, "newest projectile is last");
			CHECK(spheresOf(*world).size() <= groupSize + maxProjectiles && world->bodyCount() <= playground.worldCapacity(), "sphere count bounded");
			for (std::size_t s = 0; s < 10; ++s) CHECK(checkedStep(playground, error), "bounded step: " << error);
		}
		CHECK(playground.shotsSinceReset() == maxProjectiles + 3, "shot count");

		// Culling: launched along +X from inside the cull distance; removed after the step that
		// carries it beyond cullDistance, never before.
		street_demo::Camera edge = street_demo::lookAt({cullDistance - 3.0, 3.0, 0.0}, {cullDistance + 10.0, 3.0, 0.0});
		BodyId culled = invalidBodyId;
		CHECK(playground.launch(edge, launchSpeedMax, &culled) == LaunchResult::Launched, "launch near the cull distance");
		bool removed = false;
		for (std::size_t s = 0; s < 60 && !removed; ++s) {
			SphereBody body{};
			CHECK(world->getSphere(culled, body), "culled sphere exists before crossing");
			CHECK(std::hypot(body.position[0], body.position[2]) <= cullDistance, "sphere inside the cull distance is kept");
			const double nextX = static_cast<double>(body.position[0]) + static_cast<double>(body.velocity[0]) * dt;
			CHECK(checkedStep(playground, error), "cull step: " << error);
			removed = !world->getSphere(culled, body);
			if (removed) {
				CHECK(nextX > cullDistance - 1e-3, "removed only after crossing the cull distance (x " << nextX << ")");
				for (const BodyId id : playground.projectileIds()) CHECK(id != culled, "culled projectile left the projectile list");
				std::cout << "cull: sphere removed after step " << s + 1 << " at x ~ " << nextX << " m\n";
			}
		}
		CHECK(removed, "sphere beyond the cull distance is removed");

		// Speed clamping.
		CHECK(clampLaunchSpeed(0.0f) == launchSpeedMin && clampLaunchSpeed(-5.0f) == launchSpeedMin, "low speeds clamp to min");
		CHECK(clampLaunchSpeed(1000.0f) == launchSpeedMax && clampLaunchSpeed(std::numeric_limits<float>::infinity()) == launchSpeedMax, "high speeds clamp to max");
		CHECK(clampLaunchSpeed(std::numeric_limits<float>::quiet_NaN()) == launchSpeedMin, "NaN clamps to min");
		CHECK(clampLaunchSpeed(launchSpeedDefault) == launchSpeedDefault, "default speed is in range");
		CHECK(launchSpeedMin <= launchSpeedDefault && launchSpeedDefault <= launchSpeedMax && launchSpeedStep > 0.0f, "speed range ordered");
		for (const float requested : {1000.0f, 0.5f}) {
			CHECK(playground.reset(error), "reset: " << error);
			BodyId id = invalidBodyId;
			CHECK(playground.launch(startCamera(), requested, &id) == LaunchResult::Launched, "clamped launch accepted");
			SphereBody body{};
			CHECK(playground.world().getSphere(id, body), "clamped projectile exists");
			const double speed = std::sqrt(static_cast<double>(body.velocity[0]) * body.velocity[0] +
				static_cast<double>(body.velocity[1]) * body.velocity[1] + static_cast<double>(body.velocity[2]) * body.velocity[2]);
			const double expected = requested > launchSpeedMax ? launchSpeedMax : launchSpeedMin;
			CHECK(std::fabs(speed - expected) <= 1e-4, "launch speed " << requested << " clamped to " << expected << " (got " << speed << ")");
		}

		// Refused launches add nothing: start point above maxLaunchHeight, or overlapping a group sphere.
		CHECK(playground.reset(error), "reset: " << error);
		const std::size_t count = playground.world().bodyCount();
		CHECK(playground.launch(street_demo::lookAt({0.0, maxLaunchHeight + 5.0, 10.0}, {0.0, maxLaunchHeight + 5.0, 0.0}), launchSpeedDefault)
			== LaunchResult::TooHigh, "launch above maxLaunchHeight refused");
		const auto group = groupPositions();
		const street_demo::Vec3 onSphere{group[0][0], group[0][1], group[0][2] + launchDistance};
		CHECK(playground.launch(street_demo::lookAt(onSphere, {group[0][0], group[0][1], group[0][2] - 5.0}), launchSpeedDefault)
			== LaunchResult::Blocked, "launch overlapping a group sphere refused");
		CHECK(playground.world().bodyCount() == count && playground.shotsSinceReset() == 0, "refused launches add nothing");
	}

	std::cout << "largest sphere speed in all scenarios " << largestSpeedSeen << " m/s (|v| * dt " << largestSpeedSeen * dt << " m <= 0.5 m)\n";
	std::cout << "test_street_playground: PASS\n";
	return 0;
}
