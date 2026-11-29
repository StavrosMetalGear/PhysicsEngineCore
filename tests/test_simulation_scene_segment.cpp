#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(3, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId player = world.addSphere({{0.0f, 4.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId obstacle = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	CHECK(player != invalidBodyId && obstacle != invalidBodyId, "scene created");
	SceneSegmentHit hit{SegmentHitKind::Floor, 99, 99.0f};
	CHECK(world.querySceneSegment({0.0f, 4.0f, 0.0f}, {0.0f, -4.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Sphere && hit.id == player && hit.fraction == 0.0f, "inside sphere hits first");
	CHECK(world.querySceneSegment({0.0f, 4.0f, 0.0f}, {0.0f, -4.0f, 0.0f}, hit, player) &&
		hit.kind == SegmentHitKind::Sphere && hit.id == obstacle && hit.fraction == 0.1875f,
		"self exclusion reveals obstacle before floor");
	CHECK(world.querySceneSegment({0.0f, -1.0f, 0.0f}, {0.0f, 4.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Floor && hit.id == invalidBodyId && hit.fraction == 0.0f,
		"start inside floor wins over later spheres");
	CHECK(world.querySceneSegment({4.0f, 4.0f, 0.0f}, {4.0f, 2.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::None && hit.id == invalidBodyId && hit.fraction == 0.0f, "miss resets result");
	CHECK(world.querySceneSegment({4.0f, 2.0f, 0.0f}, {4.0f, 2.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::None, "zero length above floor misses");
	CHECK(world.querySceneSegment({4.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Floor && hit.fraction == 0.0f, "zero length on floor hits");
	CHECK(world.removeSphere(obstacle) && world.querySceneSegment({0.0f, 4.0f, 0.0f}, {0.0f, -4.0f, 0.0f}, hit, player) &&
		hit.kind == SegmentHitKind::Floor && hit.fraction == 0.5f, "removal reveals floor");
	const BodyId tie = world.addSphere({{4.0f, -0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	CHECK(tie != invalidBodyId && world.querySceneSegment({4.0f, 2.0f, 0.0f}, {4.0f, -2.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Floor && hit.id == invalidBodyId && hit.fraction == 0.5f,
		"floor wins equal returned fractions");
	CHECK(world.setSpherePosition(tie, {4.0f, -2.0f, 0.0f}) &&
		world.querySceneSegment({4.0f, 2.0f, 0.0f}, {4.0f, -4.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Floor && hit.fraction > 0.0f && hit.fraction < 1.0f,
		"floor precedes teleported sphere");
	const BodyId almostTie = world.addSphere({{8.0f, -0.5f, 0.0f}, {0.0f, 0.0f, 0.0f},
		std::nextafter(0.5f, 1.0f), true});
	SphereSegmentHit sphereHit{};
	CHECK(almostTie != invalidBodyId &&
		world.querySegment({8.0f, 1000.0f, 0.0f}, {8.0f, -1000.0f, 0.0f}, sphereHit) &&
		sphereHit.id == almostTie && sphereHit.fraction == 0.5f &&
		world.querySceneSegment({8.0f, 1000.0f, 0.0f}, {8.0f, -1000.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Floor && hit.fraction == 0.5f, "rounded tie favors floor");
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float infinity = std::numeric_limits<float>::infinity();
	hit = {SegmentHitKind::Sphere, 99, 0.75f};
	CHECK(!world.querySceneSegment({nan, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Sphere && hit.id == 99 && hit.fraction == 0.75f,
		"invalid start leaves output unchanged");
	CHECK(!world.querySceneSegment({0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, infinity}, hit, player) &&
		hit.kind == SegmentHitKind::Sphere && hit.id == 99 && hit.fraction == 0.75f,
		"invalid end leaves output unchanged");
	SphereBody observed{};
	CHECK(world.stepCount() == 0 && world.bodyCount() == 3 && world.getSphere(player, observed) &&
		observed.position[1] == 4.0f, "query does not mutate world");
	const float maximum = std::numeric_limits<float>::max();
	CHECK(world.querySceneSegment({maximum, maximum, 0.0f}, {maximum, -maximum, 0.0f}, hit) &&
		hit.kind == SegmentHitKind::Floor && hit.fraction == 0.5f, "extreme finite floor crossing");
	std::cout << "Simulation scene segment checks passed.\n";
	return 0;
}
