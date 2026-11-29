#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool near(float actual, float expected)
{
	return std::fabs(actual - expected) < 1.0e-6f;
}

int main()
{
	SimulationWorld world(4, 0.1f, {0.0f, 0.0f, 0.0f});
	const BodyId far = world.addSphere({{6.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f, true});
	const BodyId nearId = world.addSphere({{3.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f});
	const BodyId tie = world.addSphere({{3.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f, true});
	CHECK(far != invalidBodyId && nearId != invalidBodyId && tie != invalidBodyId, "bodies created");
	SphereSegmentHit hit{99, 99.0f};
	CHECK(world.querySegment({0.0f, 3.0f, 0.0f}, {10.0f, 3.0f, 0.0f}, hit) &&
		hit.id == nearId && near(hit.fraction, 0.2f), "nearest hit wins over insertion order; tie keeps first");
	CHECK(world.querySegment({0.0f, 4.0f, 0.0f}, {10.0f, 4.0f, 0.0f}, hit) &&
		hit.id == nearId && near(hit.fraction, 0.3f), "tangent counts as hit");
	CHECK(world.querySegment({0.0f, 3.0f, 0.0f}, {2.0f, 3.0f, 0.0f}, hit) &&
		hit.id == nearId && near(hit.fraction, 1.0f), "endpoint contact included");
	CHECK(world.querySegment({3.0f, 3.0f, 0.0f}, {10.0f, 3.0f, 0.0f}, hit) &&
		hit.id == nearId && hit.fraction == 0.0f, "inside starts at zero");
	CHECK(world.querySegment({3.0f, 3.0f, 0.0f}, {10.0f, 3.0f, 0.0f}, hit, nearId) &&
		hit.id == tie && hit.fraction == 0.0f, "ignored body reveals another overlapping body");
	CHECK(world.querySegment({0.0f, 3.0f, 0.0f}, {10.0f, 3.0f, 0.0f}, hit, far) &&
		hit.id == nearId && near(hit.fraction, 0.2f), "ignoring farther body preserves nearer hit");
	CHECK(world.querySegment({0.0f, 3.0f, 0.0f}, {10.0f, 3.0f, 0.0f}, hit, 999) &&
		hit.id == nearId && near(hit.fraction, 0.2f), "unknown ignored id excludes nothing");
	CHECK(world.querySegment({2.0f, 3.0f, 0.0f}, {0.0f, 3.0f, 0.0f}, hit) &&
		hit.id == nearId && hit.fraction == 0.0f, "boundary start moving away hits at zero");
	CHECK(world.querySegment({3.0f, 3.0f, 0.0f}, {3.0f, 3.0f, 0.0f}, hit) &&
		hit.id == nearId && hit.fraction == 0.0f, "zero-length point inside");
	CHECK(world.querySegment({0.0f, 3.0f, 0.0f}, {0.0f, 3.0f, 0.0f}, hit) &&
		hit.id == invalidBodyId && hit.fraction == 0.0f, "zero-length point outside misses");
	CHECK(world.querySegment({0.0f, 4.01f, 0.0f}, {10.0f, 4.01f, 0.0f}, hit) &&
		hit.id == invalidBodyId && hit.fraction == 0.0f, "miss resets result");
	CHECK(world.querySegment({0.0f, 3.0f, 0.0f}, {-10.0f, 3.0f, 0.0f}, hit) &&
		hit.id == invalidBodyId, "sphere behind segment misses");
	hit = {99, 99.0f};
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float infinity = std::numeric_limits<float>::infinity();
	CHECK(!world.querySegment({nan, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, hit) &&
		hit.id == 99 && hit.fraction == 99.0f, "invalid start leaves result unchanged");
	CHECK(!world.querySegment({0.0f, 0.0f, 0.0f}, {0.0f, infinity, 0.0f}, hit) &&
		hit.id == 99 && hit.fraction == 99.0f, "invalid end leaves result unchanged");
	CHECK(world.removeSphere(nearId) && world.setSpherePosition(tie, {20.0f, 3.0f, 0.0f}) &&
		world.querySegment({0.0f, 3.0f, 0.0f}, {10.0f, 3.0f, 0.0f}, hit, nearId) &&
		hit.id == far && near(hit.fraction, 0.5f), "query reflects removals and teleports");
	CHECK(world.querySegment({0.0f, 3.0f, 0.0f}, {10.0f, 3.0f, 0.0f}, hit, far) &&
		hit.id == invalidBodyId && hit.fraction == 0.0f, "ignoring only hit gives miss");
	hit = {99, 99.0f};
	CHECK(!world.querySegment({nan, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, hit, far) &&
		hit.id == 99 && hit.fraction == 99.0f, "invalid query with ignored id leaves output unchanged");
	CHECK(world.stepCount() == 0, "queries and commands do not step");

	SimulationWorld extremes(1, 0.1f, {0.0f, 0.0f, 0.0f});
	const float max = std::numeric_limits<float>::max();
	const BodyId extreme = extremes.addSphere({{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, max * 0.25f, true});
	CHECK(extreme != invalidBodyId && extremes.querySegment({-max, 0.0f, 0.0f}, {max, 0.0f, 0.0f}, hit) &&
		hit.id == extreme && near(hit.fraction, 0.375f), "extreme finite segment uses wide intermediates");
	CHECK(extremes.querySegment({-max, max, 0.0f}, {max, max, 0.0f}, hit) &&
		hit.id == invalidBodyId, "extreme finite miss");
	std::cout << "Simulation segment checks passed.\n";
	return 0;
}
