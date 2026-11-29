#include "experimental/SimulationWorld.h"

#include <initializer_list>
#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(4, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId first = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId second = world.addSphere({{1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	const BodyId third = world.addSphere({{2.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId outside = world.addSphere({{10.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(first && second && third && outside, "bodies added");

	for (bool box : {false, true}) {
		auto query = [&](BodyId* results, std::size_t capacity, std::size_t& count, BodyId ignored) {
			return box ? world.queryAabb({-0.5f, 1.5f, -0.5f}, {2.5f, 2.5f, 0.5f}, results, capacity, count, ignored)
				: world.querySphere({1.0f, 2.0f, 0.0f}, 1.5f, results, capacity, count, ignored);
		};
		BodyId results[4] = {99, 99, 99, 99};
		std::size_t count = 99;
		CHECK(query(results, 4, count, invalidBodyId) && count == 3 && results[0] == first &&
			results[1] == second && results[2] == third && results[3] == 99, "unfiltered insertion order");
		CHECK(query(results, 4, count, first) && count == 2 && results[0] == second && results[1] == third,
			"ignore first dynamic body");
		CHECK(query(results, 4, count, second) && count == 2 && results[0] == first && results[1] == third,
			"ignore middle static body");
		CHECK(query(results, 4, count, third) && count == 2 && results[0] == first && results[1] == second,
			"ignore last matching body");
		CHECK(query(results, 4, count, outside) && count == 3 && results[0] == first && results[2] == third,
			"ignoring nonmatching body changes nothing");
		CHECK(query(results, 4, count, 9999) && count == 3 && results[0] == first && results[2] == third,
			"unknown id changes nothing");
		results[0] = 99;
		results[1] = 99;
		CHECK(query(results, 1, count, first) && count == 2 && results[0] == second && results[1] == 99,
			"filter applied before truncation and counting");
		CHECK(query(nullptr, 0, count, first) && count == 2, "count-only query excludes body");
		count = 77;
		CHECK(!query(nullptr, 1, count, first) && count == 77, "invalid buffer preserves count");
	}

	BodyId results[4] = {88, 88, 88, 88};
	std::size_t count = 77;
	const float nan = std::numeric_limits<float>::quiet_NaN();
	CHECK(!world.querySphere({nan, 2.0f, 0.0f}, 1.0f, results, 4, count, first) &&
		!world.querySphere({0.0f, 2.0f, 0.0f}, -1.0f, results, 4, count, first) &&
		!world.queryAabb({2.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, results, 4, count, first) &&
		!world.queryAabb({0.0f, nan, 0.0f}, {1.0f, 1.0f, 1.0f}, results, 4, count, first) &&
		count == 77 && results[0] == 88 && results[1] == 88, "invalid geometry preserves outputs");
	CHECK(world.removeSphere(second), "remove static body");
	const BodyId replacement = world.addSphere({{1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	CHECK(replacement != invalidBodyId && replacement != second, "replacement gets fresh id");
	CHECK(world.querySphere({1.0f, 2.0f, 0.0f}, 1.5f, results, 4, count, second) && count == 3 &&
		results[0] == first && results[1] == third && results[2] == replacement, "stale ignored id excludes nothing");
	CHECK(world.queryAabb({-0.5f, 1.5f, -0.5f}, {2.5f, 2.5f, 0.5f}, results, 4, count, replacement) &&
		count == 2 && results[0] == first && results[1] == third, "replacement can be ignored");
	CHECK(world.setSpherePosition(first, {20.0f, 2.0f, 0.0f}) &&
		world.querySphere({1.0f, 2.0f, 0.0f}, 1.5f, results, 4, count, third) &&
		count == 1 && results[0] == replacement, "query sees teleport and exclusion");
	SimulationWorld other(1, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId otherId = other.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f});
	CHECK(otherId == first && other.querySphere({0.0f, 2.0f, 0.0f}, 0.0f, nullptr, 0, count, first) &&
		count == 0, "world-local numeric id can exclude a body in another world");
	SphereBody observed{};
	CHECK(world.stepCount() == 0 && world.bodyCount() == 4 && world.getSphere(third, observed) &&
		observed.position == (std::array<float, 3>{2.0f, 2.0f, 0.0f}), "queries do not mutate world");
	std::cout << "Simulation overlap filter checks passed.\n";
	return 0;
}
