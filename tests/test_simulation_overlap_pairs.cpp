#include "experimental/SimulationWorld.h"

#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool pairIs(const SphereOverlapPair& pair, BodyId first, BodyId second)
{
	return pair.first == first && pair.second == second;
}

int main()
{
	SimulationWorld world(5, 0.125f, {0.0f, 0.0f, 0.0f});
	SphereOverlapPair pairs[6]{{99, 99}, {99, 99}, {99, 99}, {99, 99}, {99, 99}, {99, 99}};
	std::size_t count = 99;
	CHECK(world.querySpherePairs(nullptr, 0, count) && count == 0, "empty query");
	const BodyId a = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f});
	const BodyId b = world.addSphere({{2.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f, true});
	const BodyId c = world.addSphere({{1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f, true});
	const BodyId d = world.addSphere({{8.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(a && b && c && d, "bodies created");
	CHECK(world.querySpherePairs(pairs, 6, count) && count == 3 && pairIs(pairs[0], a, b) &&
		pairIs(pairs[1], a, c) && pairIs(pairs[2], b, c) && pairIs(pairs[3], 99, 99),
		"touching and overlapping pairs include static-static in nested order");
	pairs[1] = {77, 77};
	CHECK(world.querySpherePairs(pairs, 1, count) && count == 3 && pairIs(pairs[0], a, b) &&
		pairIs(pairs[1], 77, 77), "truncated result reports full count");
	CHECK(world.querySpherePairs(nullptr, 0, count) && count == 3, "count-only query");
	count = 88;
	CHECK(!world.querySpherePairs(nullptr, 1, count) && count == 88, "invalid buffer preserves count");
	CHECK(world.stepCount() == 0 && world.bodyCount() == 4, "query does not advance world");
	CHECK(world.removeSphere(b) && world.setSpherePosition(d, {1.0f, 2.0f, 0.0f}) &&
		world.querySpherePairs(pairs, 6, count) && count == 3 && pairIs(pairs[0], a, c) &&
		pairIs(pairs[1], a, d) && pairIs(pairs[2], c, d), "removal and teleport visible immediately");
	const BodyId e = world.addSphere({{20.0f, 2.0f, 0.0f}, {-8.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(e != invalidBodyId && world.setSpherePosition(d, {18.0f, 2.0f, 0.0f}) && world.step() &&
		world.querySpherePairs(pairs, 6, count), "query after successful step");
	bool found = false;
	for (std::size_t i = 0; i < count; ++i) if (pairIs(pairs[i], d, e)) found = true;
	CHECK(found, "post-step touching pair visible");

	const float maximum = std::numeric_limits<float>::max();
	SimulationWorld extreme(3, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId x = extreme.addSphere({{maximum, 0.0f, 0.0f}, {}, maximum, true});
	const BodyId y = extreme.addSphere({{-maximum, 0.0f, 0.0f}, {}, maximum, true});
	const BodyId z = extreme.addSphere({{-maximum, maximum, 0.0f}, {}, maximum, true});
	CHECK(x && y && z && extreme.querySpherePairs(pairs, 6, count) && count == 2 &&
		pairIs(pairs[0], x, y) && pairIs(pairs[1], y, z), "extreme finite touching and separation");
	std::cout << "Simulation overlap pair checks passed.\n";
	return 0;
}
