#include "examples/simulation_multi_chunk_guard.h"

#include <cfenv>
#include <iostream>
#include <limits>

using namespace simulation_multi_chunk_guard;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static Chunk makeChunk()
{
	return {{SphereBody{{-10.0f, 3.0f, 0.0f}, {}, 0.5f, true},
		SphereBody{{-12.0f, 3.0f, 0.0f}, {}, 0.5f, true}}};
}

static bool same(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius && a.mass == b.mass && a.isStatic == b.isStatic;
}

int main()
{
	SimulationWorld world(8, 0.25f, {}); Chunk chunk = makeChunk();
	const BodyId a = world.addSphere({{0.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.25f});
	const BodyId b = world.addSphere({{3.0f, 3.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, 0.25f});
	CHECK(a && b && load(world, chunk), "setup");
	CHECK(guardedStep(world, chunk, -5.0f, 4.0f, 0.5f) == Result::Stepped, "two separated bodies step");
	std::array<SphereSnapshot, 8> before{}, after{}; std::size_t n = 0, m = 0;
	CHECK(world.copySpheres(before.data(), before.size(), n) &&
		guardedStep(world, chunk, -5.0f, 3.5f, 0.5f) == Result::Paused && world.stepCount() == 1 &&
		world.copySpheres(after.data(), after.size(), m) && n == m, "boundary pauses without tick advance");
	for (std::size_t i = 0; i < n; ++i) CHECK(before[i].id == after[i].id && same(before[i].body, after[i].body), "pause preserves every body");
	CHECK(guardedStep(world, chunk, -5.0f, 6.0f, 0.5f) == Result::Stepped, "expanded trusted interval permits recovery");
	CHECK(world.setSpherePosition(b, {1.5f, 3.0f, 0.0f}) && world.setSphereVelocity(b, {-1.0f, 0.0f, 0.0f}) &&
		guardedStep(world, chunk, -5.0f, 6.0f, 0.5f) == Result::Paused && world.stepCount() == 2, "crossing dynamic sweeps pause");
	CHECK(world.setSpherePosition(b, {3.0f, 3.0f, 0.0f}) && world.setSphereVelocity(b, {0.0f, 1.0f, 0.0f}) &&
		guardedStep(world, chunk, -5.0f, 6.0f, 0.5f) == Result::Paused, "vertical velocity rejected");
	CHECK(world.setSphereVelocity(b, {}) && world.setSpherePosition(b, {3.0f, 0.25f, 0.0f}) &&
		guardedStep(world, chunk, -5.0f, 6.0f, 0.5f) == Result::Paused, "floor contact rejected");
	CHECK(world.setSpherePosition(b, {3.0f, 3.0f, 0.0f}) && world.setSpherePosition(chunk.ids[0], {0.75f, 3.0f, 5.0f}) &&
		guardedStep(world, chunk, -5.0f, 6.0f, 0.5f) == Result::Paused, "static X overlap rejected even in separate lane");
	CHECK(world.setSpherePosition(chunk.ids[0], {-10.0f, 3.0f, 0.0f}) &&
		guardedStep(world, chunk, -5.0f, 6.0f, 0.25f) == Result::Paused &&
		guardedStep(world, chunk, -5.0f, 6.0f, std::numeric_limits<float>::quiet_NaN()) == Result::Paused,
		"displacement margin and invalid policy rejected");
	const int rounding = std::fegetround();
	if (rounding != -1 && std::fesetround(FE_DOWNWARD) == 0) {
		const Result r = guardedStep(world, chunk, -5.0f, 6.0f, 0.5f);
		const int restored = std::fesetround(rounding);
		CHECK(restored == 0 && r == Result::Paused, "non-nearest rounding rejected");
	}
	CHECK(world.removeSphere(chunk.ids[0]) && guardedStep(world, chunk, -5.0f, 6.0f, 0.5f) == Result::Paused,
		"stale chunk rejected");
	SimulationWorld other(3, 0.25f, {});
	CHECK(guardedStep(other, chunk, -5.0f, 6.0f, 0.5f) == Result::Paused, "wrong world rejected");
	SimulationWorld gravity(4, 0.25f, {0.0f, -1.0f, 0.0f}); Chunk gravityChunk = makeChunk();
	CHECK(gravity.addSphere({{0.0f, 3.0f, 0.0f}, {}, 0.25f}) && load(gravity, gravityChunk) &&
		guardedStep(gravity, gravityChunk, -5.0f, 6.0f, 0.5f) == Result::Paused, "gravity rejected");
	SimulationWorld crowded(17, 0.25f, {}); Chunk crowdedChunk = makeChunk();
	CHECK(crowded.addSphere({{0.0f, 3.0f, 0.0f}, {}, 0.25f}) && load(crowded, crowdedChunk), "crowded setup");
	for (int i = 0; i < 14; ++i) CHECK(crowded.addSphere({{20.0f + i * 2.0f, 3.0f, 0.0f}, {}, 0.25f, true}), "add static");
	CHECK(guardedStep(crowded, crowdedChunk, -5.0f, 6.0f, 0.5f) == Result::Paused && crowded.stepCount() == 0,
		"truncated snapshot rejected");
	SimulationWorld empty(2, 0.25f, {}); Chunk emptyChunk = makeChunk();
	CHECK(load(empty, emptyChunk) && guardedStep(empty, emptyChunk, -5.0f, 6.0f, 0.5f) == Result::Paused,
		"world without dynamics rejected");
	SimulationWorld large(3, 2.0f, {}); Chunk largeChunk = makeChunk();
	CHECK(large.addSphere({{0.0f, 3.0f, 0.0f}, {std::numeric_limits<float>::max(), 0.0f, 0.0f}, 0.25f}) &&
		load(large, largeChunk) && guardedStep(large, largeChunk, -10.0f, 10.0f, std::numeric_limits<float>::max()) == Result::Paused &&
		large.stepCount() == 0, "overflowing movement rejected");
	SimulationWorld boundary(4, 0.25f, {}); Chunk boundaryChunk = makeChunk();
	CHECK(boundary.addSphere({{0.0f, 3.0f, 0.0f}, {}, 0.25f}) &&
		boundary.addSphere({{1.0f, 3.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 0.25f}) && load(boundary, boundaryChunk) &&
		guardedStep(boundary, boundaryChunk, -5.0f, 5.0f, 0.5f) == Result::Stepped,
		"separated approaching bodies allowed");
	CHECK(guardedStep(boundary, boundaryChunk, -5.0f, 5.0f, 0.5f) == Result::Paused && boundary.stepCount() == 1,
		"touching swept intervals rejected");
	SimulationWorld roundingWorld(4, 0.5f, {}); Chunk roundingChunk = makeChunk();
	const BodyId p = roundingWorld.addSphere({{0.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId q = roundingWorld.addSphere({{-3.0f, 3.0f, 0.0f}, {}, 0.25f});
	CHECK(p && q && load(roundingWorld, roundingChunk) &&
		guardedStep(roundingWorld, roundingChunk, -5.0f, 1.0f, 1.0f) == Result::Paused &&
		roundingWorld.stepCount() == 0, "exact boundary rejected");
	CHECK(guardedStep(roundingWorld, roundingChunk, -5.0f, std::nextafter(1.0f, 2.0f), 1.0f) == Result::Stepped,
		"one float of boundary clearance accepted");
	CHECK(roundingWorld.setSpherePosition(q, {2.0f, 3.0f, 0.0f}) &&
		guardedStep(roundingWorld, roundingChunk, -5.0f, 3.0f, 1.0f) == Result::Stepped &&
		roundingWorld.setSpherePosition(q, {1.75f, 3.0f, 0.0f}) &&
		guardedStep(roundingWorld, roundingChunk, -5.0f, 3.0f, 1.0f) == Result::Paused,
		"potential contact is checked again after host mutation");
	std::array<SphereSnapshot, 4> frozen{}, observed{}; std::size_t frozenCount = 0, observedCount = 0;
	CHECK(roundingWorld.copySpheres(frozen.data(), frozen.size(), frozenCount), "capture before invalid mappings");
	const auto originalIds = roundingChunk.ids;
	roundingChunk.ids[1] = roundingChunk.ids[0];
	CHECK(guardedStep(roundingWorld, roundingChunk, -5.0f, 3.0f, 1.0f) == Result::Paused, "duplicate mapping rejected");
	roundingChunk.ids = {originalIds[0], q};
	CHECK(guardedStep(roundingWorld, roundingChunk, -5.0f, 3.0f, 1.0f) == Result::Paused, "dynamic chunk id rejected");
	roundingChunk.ids = originalIds;
	CHECK(roundingWorld.copySpheres(observed.data(), observed.size(), observedCount) && observedCount == frozenCount &&
		roundingWorld.stepCount() == 2, "rejected mappings preserve tick and count");
	for (std::size_t i = 0; i < frozenCount; ++i)
		CHECK(frozen[i].id == observed[i].id && same(frozen[i].body, observed[i].body), "rejected mapping preserves all bodies");
	std::cout << "Multi-body streaming guard checks passed.\n";
	return 0;
}
