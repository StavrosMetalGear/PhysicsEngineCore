#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace physics::experimental;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(5, 0.125f, {});
	const BodyId first = world.addStaticBox({{0, 1, 0}, {2, 3, 2}});
	const BodyId second = world.addStaticBox({{0, 1, 0}, {2, 3, 2}});
	const BodyId far = world.addStaticBox({{5, 1, 0}, {6, 3, 2}});
	const BodyId sphere = world.addSphere({{1, 2, 1}, {}, 0.5f, true});
	CHECK(first && second && far && sphere, "setup");
	BodyId ids[2]{99, 99}; std::size_t count = 99;
	CHECK(world.queryBoxesSphere({-0.5f, 2, 1}, 0.5f, ids, 1, count) && count == 2 && ids[0] == first && ids[1] == 99, "face touch and truncation");
	CHECK(world.queryBoxesSphere({-0.3f, 0.6f, 1}, 0.5f, ids, 2, count) && count == 2, "edge contact");
	CHECK(world.queryBoxesSphere({-0.25f, 0.75f, -0.25f}, 0.5f, ids, 2, count) && count == 2, "corner overlap");
	CHECK(world.queryBoxesSphere({-1, 0, -1}, 0.5f, ids, 2, count) && count == 0, "corner separation");
	CHECK(world.queryBoxesSphere({1, 2, 1}, 0, ids, 2, count, first) && count == 1 && ids[0] == second, "inside point and ignore");
	CHECK(world.queryBoxesAabb({2, 3, 2}, {2, 3, 2}, nullptr, 0, count) && count == 2, "point touches corner count only");
	CHECK(world.queryBoxesAabb({2.1f, 3, 2}, {4, 4, 3}, ids, 2, count) && count == 0, "box separation");
	CHECK(world.queryBoxesAabb({-1, 0, -1}, {6, 4, 3}, ids, 2, count, second) && count == 2 && ids[0] == first && ids[1] == far, "box order and filter");
	const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
	ids[0] = 77; count = 88;
	CHECK(!world.queryBoxesSphere({nan, 0, 0}, 1, ids, 1, count) && !world.queryBoxesSphere({0, 0, 0}, -1, ids, 1, count) &&
		!world.queryBoxesSphere({0, 0, 0}, 1, nullptr, 1, count) && !world.queryBoxesAabb({2, 0, 0}, {1, 1, 1}, ids, 1, count) &&
		!world.queryBoxesAabb({0, 0, 0}, {inf, 1, 1}, ids, 1, count) && ids[0] == 77 && count == 88, "invalid overlap output unchanged");
	BoxSegmentHit hit{99, 99};
	CHECK(world.queryBoxSegment({-2, 2, 1}, {8, 2, 1}, hit) && hit.id == first && std::fabs(hit.fraction - 0.2f) < 1e-6f, "nearest face and tie");
	CHECK(world.queryBoxSegment({-2, 3, 2}, {0, 3, 2}, hit, first) && hit.id == second && hit.fraction == 1, "corner endpoint and ignore");
	CHECK(world.queryBoxSegment({-2, 1, 1}, {2, 1, 1}, hit) && hit.id == first && hit.fraction == 0.5f, "edge contact");
	CHECK(world.queryBoxSegment({-2, 3.01f, 1}, {2, 3.01f, 1}, hit) && hit.id == invalidBodyId, "parallel separation");
	CHECK(world.queryBoxSegment({1, 2, 1}, {4, 2, 1}, hit) && hit.id == first && hit.fraction == 0, "inside start");
	CHECK(world.queryBoxSegment({0, 1, 0}, {0, 1, 0}, hit) && hit.id == first && hit.fraction == 0, "zero segment on corner");
	CHECK(world.queryBoxSegment({-1, 2, 3}, {-1, 2, 3}, hit) && hit.id == invalidBodyId && hit.fraction == 0, "point miss");
	CHECK(world.queryBoxSegment({-1, 3, 1}, {3, 3, 1}, hit) && hit.id == first && hit.fraction == 0.25f, "parallel tangent face");
	hit = {99, 99}; CHECK(!world.queryBoxSegment({nan, 0, 0}, {0, 0, 0}, hit) && hit.id == 99 && hit.fraction == 99, "invalid segment unchanged");
	FullSceneSegmentHit full{}; SceneSegmentHit old{};
	CHECK(world.querySceneSegment({-2, 2, 1}, {8, 2, 1}, old) && old.kind == SegmentHitKind::Sphere &&
		world.queryFullSceneSegment({-2, 2, 1}, {8, 2, 1}, full) && full.kind == FullSceneSegmentHitKind::Box && full.id == first, "combined adds box without changing old query");
	CHECK(world.queryFullSceneSegment({1, 2, 1}, {1, -2, 1}, full) && full.kind == FullSceneSegmentHitKind::Sphere, "sphere wins float tie with box");
	CHECK(world.queryFullSceneSegment({-2, 2, 1}, {8, 2, 1}, full, first) && full.kind == FullSceneSegmentHitKind::Box && full.id == second, "combined ignores selected box");
	CHECK(world.queryFullSceneSegment({1, 2, 1}, {1, 2, 1}, full, sphere) && full.kind == FullSceneSegmentHitKind::Box && full.id == first, "combined ignores sphere");
	CHECK(world.queryFullSceneSegment({1, 0, 1}, {1, 2, 1}, full) && full.kind == FullSceneSegmentHitKind::Floor, "floor wins tie");
	full = {FullSceneSegmentHitKind::Box, 99, 99};
	CHECK(!world.queryFullSceneSegment({0, inf, 0}, {0, 0, 0}, full) && full.kind == FullSceneSegmentHitKind::Box && full.id == 99 && full.fraction == 99, "combined invalid unchanged");
	CHECK(world.removeStaticBox(first) && world.queryBoxSegment({-2, 2, 1}, {8, 2, 1}, hit, first) && hit.id == second &&
		world.queryBoxesSphere({1, 2, 1}, 0, ids, 2, count, first) && count == 1 && ids[0] == second, "stale ignored ID excludes nothing");
	SimulationWorld extreme(1, 0.125f, {}); const float max = std::numeric_limits<float>::max();
	const BodyId ex = extreme.addStaticBox({{-max / 2, -1, -1}, {max / 2, 1, 1}});
	CHECK(ex && extreme.queryBoxSegment({-max, 0, 0}, {max, 0, 0}, hit) && hit.id == ex && hit.fraction == 0.25f &&
		extreme.queryBoxesSphere({max, 0, 0}, max / 2, ids, 2, count) && count == 1, "extreme finite values");
	CHECK(world.stepCount() == 0, "queries do not step");
	std::cout << "Static box query checks passed.\n";
	return 0;
}
