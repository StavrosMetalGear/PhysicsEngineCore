#include "experimental/SimulationWorld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
#include <vector>

// M4a RB-001: dynamic cube state, validation, ID sharing, get/copy/remove, free integration
// (linear exact per step, quaternion rotation and normalization), transactional failure and
// no steady-state allocation. Contacts are not part of this test.

using namespace physics::experimental;

static std::uint64_t allocationCount = 0;

void* operator new(std::size_t size)
{
	++allocationCount;
	if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
	throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
	++allocationCount;
	if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
	throw std::bad_alloc();
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
	++allocationCount;
	return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
	++allocationCount;
	return std::malloc(size == 0 ? 1 : size);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr double pi = 3.14159265358979323846;

DynamicBoxBody cube(std::array<float, 3> position, std::array<float, 3> velocity = {0.0f, 0.0f, 0.0f},
	std::array<float, 3> angularVelocity = {0.0f, 0.0f, 0.0f}, float halfExtent = 0.5f, float mass = 2.0f)
{
	return {position, {1.0f, 0.0f, 0.0f, 0.0f}, velocity, angularVelocity, {halfExtent, halfExtent, halfExtent}, mass};
}

bool sameBits(const void* a, const void* b, std::size_t size) { return std::memcmp(a, b, size) == 0; }

bool sameBox(const DynamicBoxBody& a, const DynamicBoxBody& b)
{
	return sameBits(a.position.data(), b.position.data(), sizeof(a.position)) &&
		sameBits(a.orientation.data(), b.orientation.data(), sizeof(a.orientation)) &&
		sameBits(a.velocity.data(), b.velocity.data(), sizeof(a.velocity)) &&
		sameBits(a.angularVelocity.data(), b.angularVelocity.data(), sizeof(a.angularVelocity)) &&
		sameBits(a.halfExtents.data(), b.halfExtents.data(), sizeof(a.halfExtents)) &&
		sameBits(&a.mass, &b.mass, sizeof(a.mass));
}

bool sameSphere(const SphereBody& a, const SphereBody& b)
{
	return sameBits(a.position.data(), b.position.data(), sizeof(a.position)) &&
		sameBits(a.velocity.data(), b.velocity.data(), sizeof(a.velocity)) &&
		sameBits(&a.radius, &b.radius, sizeof(a.radius)) && a.isStatic == b.isStatic &&
		sameBits(&a.mass, &b.mass, sizeof(a.mass));
}

std::vector<SphereSnapshot> spheres(const SimulationWorld& world)
{
	std::size_t total = 0;
	world.copySpheres(nullptr, 0, total);
	std::vector<SphereSnapshot> result(total);
	world.copySpheres(result.data(), result.size(), total);
	return result;
}

double quaternionNorm(const std::array<float, 4>& q)
{
	double sum = 0.0;
	for (float v : q) sum += static_cast<double>(v) * v;
	return std::sqrt(sum);
}

// Rotation angle between two unit quaternions (sign-insensitive).
double angleBetween(const std::array<float, 4>& a, const std::array<float, 4>& b)
{
	double dot = 0.0;
	for (std::size_t i = 0; i < 4; ++i) dot += static_cast<double>(a[i]) * b[i];
	dot = std::fabs(dot) / (quaternionNorm(a) * quaternionNorm(b));
	if (dot > 1.0) dot = 1.0;
	return 2.0 * std::acos(dot);
}

}

int main()
{
	// 1. Validation: every refusal leaves the world unchanged and does not consume an ID.
	{
		SimulationWorld world(3, dt, {0.0f, 0.0f, 0.0f});
		const BodyId sphere = world.addSphere({{0.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
		CHECK(sphere == 1, "first sphere ID is 1");
		const float nan = std::numeric_limits<float>::quiet_NaN();
		const float inf = std::numeric_limits<float>::infinity();
		std::vector<DynamicBoxBody> invalid;
		DynamicBoxBody body = cube({0.0f, 3.0f, 0.0f});
		{ DynamicBoxBody b = body; b.position[1] = nan; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.velocity[0] = inf; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.angularVelocity[2] = nan; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.orientation[1] = nan; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.halfExtents = {inf, inf, inf}; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.mass = nan; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.mass = 0.0f; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.mass = -1.0f; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.halfExtents = {0.0f, 0.0f, 0.0f}; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.halfExtents = {-0.5f, -0.5f, -0.5f}; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.halfExtents = {0.5f, 0.5f, 0.6f}; invalid.push_back(b); } // non-cube
		{ DynamicBoxBody b = body; b.halfExtents = {0.5f, std::nextafter(0.5f, 1.0f), 0.5f}; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.orientation = {1.0f + 2e-4f, 0.0f, 0.0f, 0.0f}; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.orientation = {0.0f, 0.0f, 0.0f, 0.0f}; invalid.push_back(b); }
		{ DynamicBoxBody b = body; b.orientation = {0.5f, 0.5f, 0.5f, 0.4996f}; invalid.push_back(b); }
		for (std::size_t index = 0; index < invalid.size(); ++index) {
			CHECK(world.addDynamicBox(invalid[index]) == invalidBodyId, "invalid dynamic box " << index << " refused");
			CHECK(world.dynamicBoxCount() == 0 && world.bodyCount() == 1, "refusal " << index << " left the world unchanged");
		}
		// Slightly non-unit orientation within 1e-4 is accepted and normalized.
		DynamicBoxBody nearUnit = body;
		nearUnit.orientation = {1.00005f, 0.0f, 0.0f, 0.0f};
		const BodyId accepted = world.addDynamicBox(nearUnit);
		CHECK(accepted == 2, "near-unit orientation accepted with the next shared ID (got " << accepted << ")");
		DynamicBoxBody stored{};
		CHECK(world.getDynamicBox(accepted, stored), "accepted box readable");
		CHECK(stored.orientation[0] == 1.0f && stored.orientation[1] == 0.0f, "orientation normalized on insertion");
		CHECK(world.bodyCount() == 1, "bodyCount keeps counting spheres and static boxes only");
		// Capacity: 3 slots shared by sphere, crate and one static box.
		CHECK(world.addStaticBox({{10.0f, 0.0f, 0.0f}, {11.0f, 1.0f, 1.0f}}) == 3, "static box takes ID 3");
		CHECK(world.addDynamicBox(body) == invalidBodyId, "capacity exhausted refuses a dynamic box");
		CHECK(world.addSphere({{0.0f, 9.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f}) == invalidBodyId, "dynamic box uses sphere capacity");
		CHECK(world.addStaticBox({{20.0f, 0.0f, 0.0f}, {21.0f, 1.0f, 1.0f}}) == invalidBodyId, "dynamic box uses static box capacity");
		CHECK(world.dynamicBoxCount() == 1, "capacity refusal left one dynamic box");
	}
	// Nonzero gravity refuses dynamic boxes (no ground contact in this batch).
	{
		const std::array<std::array<float, 3>, 3> gravities{{{0.0f, -9.81f, 0.0f}, {1e-30f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}}};
		for (const auto& gravity : gravities) {
			SimulationWorld world(4, dt, gravity);
			CHECK(world.addDynamicBox(cube({0.0f, 3.0f, 0.0f})) == invalidBodyId, "nonzero gravity refuses a dynamic box");
			CHECK(world.dynamicBoxCount() == 0, "gravity refusal left the world unchanged");
			CHECK(world.addSphere({{0.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f}) == 1, "gravity refusal consumed no ID");
		}
	}

	// 2. IDs shared with spheres and static boxes and never reused; get/copy/remove semantics.
	{
		SimulationWorld world(8, dt, {0.0f, 0.0f, 0.0f});
		const BodyId s1 = world.addSphere({{0.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
		const BodyId c1 = world.addDynamicBox(cube({3.0f, 3.0f, 0.0f}));
		const BodyId b1 = world.addStaticBox({{10.0f, 0.0f, 0.0f}, {11.0f, 1.0f, 1.0f}});
		const BodyId c2 = world.addDynamicBox(cube({6.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}));
		const BodyId c3 = world.addDynamicBox(cube({9.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.25f, 3.0f));
		CHECK(s1 == 1 && c1 == 2 && b1 == 3 && c2 == 4 && c3 == 5, "IDs are one shared sequence");
		std::size_t total = 99;
		CHECK(world.copyDynamicBoxes(nullptr, 0, total) && total == 3, "count-only copy reports 3");
		CHECK(!world.copyDynamicBoxes(nullptr, 1, total), "null buffer with nonzero capacity refused");
		std::array<DynamicBoxSnapshot, 2> two{};
		CHECK(world.copyDynamicBoxes(two.data(), two.size(), total) && total == 3, "truncated copy reports total 3");
		CHECK(two[0].id == c1 && two[1].id == c2, "copy is in insertion order");
		CHECK(two[1].body.velocity[0] == 1.0f, "copy carries the body");
		DynamicBoxBody got{};
		CHECK(world.getDynamicBox(c3, got) && got.halfExtents[0] == 0.25f && got.mass == 3.0f, "get returns the stored body");
		CHECK(!world.getDynamicBox(s1, got) && !world.getDynamicBox(b1, got) && !world.getDynamicBox(99, got), "get ignores other kinds and unknown IDs");
		SphereBody sphere{};
		CHECK(!world.getSphere(c1, sphere), "getSphere does not return a dynamic box");
		CHECK(!world.removeSphere(c1) && !world.removeStaticBox(c1), "other remove calls do not remove a dynamic box");
		CHECK(!world.removeDynamicBox(s1) && !world.removeDynamicBox(b1), "removeDynamicBox does not remove other kinds");
		CHECK(world.removeDynamicBox(c2), "remove dynamic box");
		CHECK(!world.removeDynamicBox(c2), "second remove fails");
		CHECK(world.dynamicBoxCount() == 2 && world.bodyCount() == 2, "counts after removal");
		std::array<DynamicBoxSnapshot, 3> all{};
		CHECK(world.copyDynamicBoxes(all.data(), all.size(), total) && total == 2 && all[0].id == c1 && all[1].id == c3,
			"order kept after removal");
		const BodyId c4 = world.addDynamicBox(cube({12.0f, 3.0f, 0.0f}));
		CHECK(c4 == 6, "IDs are never reused (got " << c4 << ")");
		const BodyId s2 = world.addSphere({{0.0f, 9.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
		CHECK(s2 == 7, "sphere after dynamic boxes continues the sequence");
	}

	// 3. Linear motion: x(t) = x0 + v t, exact per step in float as the code computes it; angular
	// velocity unchanged bitwise.
	{
		SimulationWorld world(4, dt, {0.0f, 0.0f, 0.0f});
		const std::array<float, 3> velocity{1.3f, -0.7f, 2.9f};
		const std::array<float, 3> angular{0.3f, -1.1f, 0.6f};
		const BodyId id = world.addDynamicBox(cube({0.1f, 3.0f, -2.0f}, velocity, angular));
		std::array<float, 3> expected{0.1f, 3.0f, -2.0f};
		for (int step = 0; step < 600; ++step) {
			CHECK(world.step(), "free step " << step);
			for (std::size_t axis = 0; axis < 3; ++axis) expected[axis] += velocity[axis] * dt;
			DynamicBoxBody body{};
			CHECK(world.getDynamicBox(id, body), "box readable");
			CHECK(sameBits(body.position.data(), expected.data(), sizeof(expected)), "position exact at step " << step);
			CHECK(sameBits(body.velocity.data(), velocity.data(), sizeof(velocity)), "velocity unchanged at step " << step);
			CHECK(sameBits(body.angularVelocity.data(), angular.data(), sizeof(angular)), "angular velocity unchanged at step " << step);
		}
		CHECK(world.stepCount() == 600, "step count");
	}

	// 4. Rotation about Y: back to the start orientation after 2*pi/|w| seconds (360 steps) within
	// 1e-3 rad; |q| within 1e-5 of 1 over 10,000 steps.
	{
		const int stepsPerTurn = 360;
		const float omega = static_cast<float>(2.0 * pi / (stepsPerTurn * static_cast<double>(dt)));
		SimulationWorld world(2, dt, {0.0f, 0.0f, 0.0f});
		const BodyId id = world.addDynamicBox(cube({0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, omega, 0.0f}));
		DynamicBoxBody start{};
		world.getDynamicBox(id, start);
		double worstNorm = 0.0;
		for (int step = 1; step <= 10000; ++step) {
			CHECK(world.step(), "rotation step " << step);
			DynamicBoxBody body{};
			world.getDynamicBox(id, body);
			worstNorm = (std::max)(worstNorm, std::fabs(quaternionNorm(body.orientation) - 1.0));
			if (step == stepsPerTurn / 4) {
				// Quarter turn about +Y: q = (cos(pi/4), 0, sin(pi/4), 0); x axis maps to -z.
				const std::array<float, 4> quarter{static_cast<float>(std::cos(pi / 4)), 0.0f, static_cast<float>(std::sin(pi / 4)), 0.0f};
				CHECK(angleBetween(body.orientation, quarter) < 1e-3, "quarter turn reached (" << angleBetween(body.orientation, quarter) << " rad)");
				CHECK(body.orientation[2] > 0.0f, "positive w about +Y gives positive y component");
			}
			if (step == stepsPerTurn) {
				const double error = angleBetween(body.orientation, start.orientation);
				CHECK(error < 1e-3, "full turn returns to start within 1e-3 rad (" << error << ")");
			}
			CHECK(body.orientation[1] == 0.0f && body.orientation[3] == 0.0f, "rotation about Y stays about Y");
		}
		CHECK(worstNorm <= 1e-5, "|q| within 1e-5 of 1 over 10,000 steps (" << worstNorm << ")");
	}

	// 5. A failed step leaves spheres, boxes, sleep state and stepCount unchanged.
	{
		SleepConfiguration sleep{true, 0.05f, 2};
		SimulationWorld world(4, dt, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, sleep);
		const BodyId moving = world.addSphere({{0.0f, 5.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
		const BodyId resting = world.addSphere({{5.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
		const BodyId fine = world.addDynamicBox(cube({10.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f}));
		const float big = std::numeric_limits<float>::max();
		const BodyId overflow = world.addDynamicBox(cube({big, 3.0f, 0.0f}, {big, 0.0f, 0.0f}));
		CHECK(moving != invalidBodyId && resting != invalidBodyId && fine != invalidBodyId && overflow != invalidBodyId, "setup");
		const std::vector<SphereSnapshot> sphereBefore = spheres(world);
		DynamicBoxBody fineBefore{}, overflowBefore{};
		world.getDynamicBox(fine, fineBefore);
		world.getDynamicBox(overflow, overflowBefore);
		bool sleepingBefore = true;
		world.isSphereSleeping(resting, sleepingBefore);
		CHECK(!world.step(), "overflowing dynamic box fails the step");
		CHECK(world.stepCount() == 0, "stepCount unchanged");
		const std::vector<SphereSnapshot> sphereAfter = spheres(world);
		CHECK(sphereAfter.size() == sphereBefore.size(), "sphere count unchanged");
		for (std::size_t i = 0; i < sphereAfter.size(); ++i)
			CHECK(sphereAfter[i].id == sphereBefore[i].id && sameSphere(sphereAfter[i].body, sphereBefore[i].body), "sphere " << i << " unchanged");
		DynamicBoxBody fineAfter{}, overflowAfter{};
		world.getDynamicBox(fine, fineAfter);
		world.getDynamicBox(overflow, overflowAfter);
		CHECK(sameBox(fineAfter, fineBefore) && sameBox(overflowAfter, overflowBefore), "dynamic boxes unchanged");
		bool sleepingAfter = true;
		world.isSphereSleeping(resting, sleepingAfter);
		CHECK(sleepingAfter == sleepingBefore, "sleep state unchanged");
		// After removing the offender the world steps, and the resting sphere falls asleep.
		CHECK(world.removeDynamicBox(overflow), "remove overflowing box");
		CHECK(world.step() && world.step() && world.stepCount() == 2, "steps succeed after removal");
		world.isSphereSleeping(resting, sleepingAfter);
		CHECK(sleepingAfter, "resting sphere sleeps after two quiet steps");
		CHECK(world.step() && world.stepCount() == 3, "third step");
		// Overflow again with a sleeping sphere present: the sleep state survives a failed step.
		CHECK(world.addDynamicBox(cube({big, 3.0f, 0.0f}, {big, 0.0f, 0.0f})) != invalidBodyId, "re-add overflow box");
		CHECK(!world.step() && world.stepCount() == 3, "failed step keeps stepCount 3");
		world.isSphereSleeping(resting, sleepingAfter);
		CHECK(sleepingAfter, "sleeping sphere still sleeping after the failed step");
	}

	// 6. A dynamic box does not affect spheres it does not touch (sphere results bitwise equal to a
	// world without the box), with and without broadphase.
	for (bool broadphase : {false, true}) {
		SimulationWorld plain(16, dt, {0.0f, 0.0f, 0.0f}, 2, 0.3f, 0.1f, {}, BroadphaseConfiguration{broadphase});
		SimulationWorld withBox(16, dt, {0.0f, 0.0f, 0.0f}, 2, 0.3f, 0.1f, {}, BroadphaseConfiguration{broadphase});
		for (SimulationWorld* world : {&plain, &withBox}) {
			world->addSphere({{0.0f, 2.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, 0.5f});
			world->addSphere({{4.0f, 2.0f, 0.0f}, {-2.0f, 0.0f, 0.0f}, 0.5f, false, 2.0f});
			world->addSphere({{2.0f, 0.5f, 3.0f}, {0.0f, 0.0f, -1.0f}, 0.4f});
			world->addSphere({{-3.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.6f, true});
			world->addStaticBox({{-1.0f, 0.0f, -6.0f}, {5.0f, 1.0f, -5.0f}});
		}
		withBox.addDynamicBox(cube({0.0f, 20.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, {0.4f, 0.0f, 0.9f}));
		for (int step = 0; step < 300; ++step) {
			CHECK(plain.step() && withBox.step(), "paired step " << step);
			const std::vector<SphereSnapshot> a = spheres(plain);
			const std::vector<SphereSnapshot> b = spheres(withBox);
			CHECK(a.size() == b.size(), "same sphere count");
			for (std::size_t i = 0; i < a.size(); ++i)
				CHECK(a[i].id == b[i].id && sameSphere(a[i].body, b[i].body), "sphere " << i << " identical at step " << step << " (broadphase " << broadphase << ")");
		}
	}

	// 7. No steady-state allocation in step() with spheres and dynamic boxes.
	for (bool broadphase : {false, true}) {
		SimulationWorld world(32, dt, {0.0f, 0.0f, 0.0f}, 4, 0.2f, 0.5f, {}, BroadphaseConfiguration{broadphase});
		for (int i = 0; i < 8; ++i)
			world.addSphere({{static_cast<float>(i) * 1.5f, 1.0f, 0.0f}, {0.3f, 0.0f, 0.1f * i}, 0.5f});
		world.addStaticBox({{-2.0f, 0.0f, 4.0f}, {14.0f, 2.0f, 5.0f}});
		for (int i = 0; i < 6; ++i)
			world.addDynamicBox(cube({static_cast<float>(i) * 2.0f, 6.0f, 0.0f}, {0.1f, 0.0f, 0.0f}, {0.2f * i, 0.5f, -0.3f}));
		CHECK(world.step() && world.step(), "warm-up steps");
		const std::uint64_t before = allocationCount;
		for (int step = 0; step < 100; ++step) CHECK(world.step(), "steady step " << step);
		const std::uint64_t allocations = allocationCount - before;
		CHECK(allocations == 0, "steady-state step() made no operator new calls (" << allocations << ", broadphase " << broadphase << ")");
	}

	std::cout << "test_simulation_dynamic_box: PASS (validation, shared IDs, get/copy/remove, linear motion, "
		"quaternion rotation and norm, transactional failure, isolation, 0 steady-state step allocations)\n";
	return 0;
}
