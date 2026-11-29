#include "experimental/SimulationWorld.h"

#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(1, 0.125f, {0.0f, -8.0f, 0.0f});
	const BodyId player = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(player != invalidBodyId, "player added");
	FloorSegmentHit result{false, 99.0f};
	CHECK(world.queryFloorSegment({2.0f, 4.0f, 3.0f}, {-2.0f, -4.0f, -3.0f}, result) &&
		result.hit && result.fraction == 0.5f, "crossing the plane in 3D");
	CHECK(world.queryFloorSegment({0.0f, 4.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, result) &&
		result.hit && result.fraction == 1.0f, "end on floor");
	CHECK(world.queryFloorSegment({0.0f, 0.0f, 0.0f}, {0.0f, 4.0f, 0.0f}, result) &&
		result.hit && result.fraction == 0.0f, "start on floor moving up");
	CHECK(world.queryFloorSegment({0.0f, -1.0f, 0.0f}, {0.0f, 4.0f, 0.0f}, result) &&
		result.hit && result.fraction == 0.0f, "start inside floor half-space");
	CHECK(world.queryFloorSegment({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, result) &&
		result.hit && result.fraction == 0.0f, "stationary point on floor");
	CHECK(world.queryFloorSegment({0.0f, 1.0f, 0.0f}, {4.0f, 1.0f, 4.0f}, result) &&
		!result.hit && result.fraction == 0.0f, "parallel segment above floor misses");
	CHECK(world.queryFloorSegment({0.0f, 1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, result) &&
		!result.hit && result.fraction == 0.0f, "stationary point above floor misses");
	const float maximum = std::numeric_limits<float>::max();
	CHECK(world.queryFloorSegment({maximum, maximum, 0.0f}, {-maximum, -maximum, 0.0f}, result) &&
		result.hit && result.fraction == 0.5f, "extreme finite crossing");
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float inf = std::numeric_limits<float>::infinity();
	result = {true, 0.75f};
	CHECK(!world.queryFloorSegment({nan, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, result) &&
		result.hit && result.fraction == 0.75f, "invalid start leaves result unchanged");
	CHECK(!world.queryFloorSegment({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, inf}, result) &&
		result.hit && result.fraction == 0.75f, "invalid end leaves result unchanged");
	SphereBody observed{};
	CHECK(world.getSphere(player, observed) && observed.position[1] == 2.0f && world.stepCount() == 0,
		"queries do not modify bodies or ticks");
	CHECK(world.step() && world.getSphere(player, observed) &&
		world.queryFloorSegment(observed.position, {observed.position[0], observed.position[1] - 3.0f, observed.position[2]}, result) &&
		result.hit && result.fraction > 0.0f && result.fraction < 1.0f && world.stepCount() == 1,
		"ground probe works after stepping");
	std::cout << "Simulation floor query checks passed.\n";
	return 0;
}
