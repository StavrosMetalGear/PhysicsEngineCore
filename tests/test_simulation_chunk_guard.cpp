#include "examples/simulation_chunk_step_guard.h"

#include <iostream>
#include <limits>

using namespace simulation_chunk_step_guard;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static Chunk makeChunk(float x)
{
	return {{SphereBody{{x, 2.0f, 4.0f}, {}, 0.5f, true},
		SphereBody{{x + 2.0f, 2.0f, 4.0f}, {}, 0.5f, true}}};
}

int main()
{
	SimulationWorld world(5, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk chunk = makeChunk(20.0f), next = makeChunk(30.0f);
	const BodyId player = world.addSphere({{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId blocker = world.addSphere({{40.0f, 2.0f, 0.0f}, {}, 0.5f, true});
	CHECK(player && blocker && load(world, chunk), "setup");
	CHECK(guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Stepped && world.stepCount() == 1,
		"safe rightward step");
	CHECK(world.setSpherePosition(player, {1.25f, 2.0f, 0.0f}) &&
		guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Paused && world.stepCount() == 1,
		"right boundary contact pauses");
	CHECK(world.setSpherePosition(player, {-1.25f, 2.0f, 0.0f}) &&
		world.setSphereVelocity(player, {-1.0f, 0.0f, 0.0f}) &&
		guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Paused && world.stepCount() == 1,
		"left boundary contact pauses");
	CHECK(world.setSpherePosition(player, {0.0f, 2.0f, 0.0f}) && world.setSphereVelocity(player, {-1.0f, 0.0f, 0.0f}) &&
		guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Stepped, "safe leftward step");
	CHECK(world.setSphereVelocity(player, {4.0f, 0.0f, 0.0f}) &&
		guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Paused && world.stepCount() == 2,
		"fast movement pauses");
	const float nan = std::numeric_limits<float>::quiet_NaN();
	CHECK(guardedStep(world, chunk, player, nan, 2.0f, 0.5f) == Result::Paused &&
		guardedStep(world, chunk, player, 2.0f, -2.0f, 0.5f) == Result::Paused &&
		guardedStep(world, chunk, player, -2.0f, 2.0f, 0.0f) == Result::Paused && world.stepCount() == 2,
		"invalid policy arguments pause");
	CHECK(world.setSphereVelocity(player, {1.0f, 0.0f, 0.0f}) &&
		world.setSpherePosition(chunk.ids[0], {0.5f, 2.0f, 4.0f}) &&
		guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Paused,
		"potential static contact pauses conservatively");
	CHECK(world.setSpherePosition(chunk.ids[0], {20.0f, 2.0f, 4.0f}) &&
		!switchChunk(world, chunk, next) && active(world, chunk) && world.stepCount() == 2,
		"capacity failure retains active chunk");
	CHECK(world.removeSphere(blocker) && switchChunk(world, chunk, next) &&
		guardedStep(world, next, player, -2.0f, 2.0f, 0.5f) == Result::Stepped,
		"recovery after failed load");
	CHECK(guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Paused &&
		guardedStep(world, next, blocker, -2.0f, 2.0f, 0.5f) == Result::Paused, "stale chunk and player rejected");
	const BodyId extra = world.addSphere({{10.0f, 2.0f, 0.0f}, {}, 0.5f});
	CHECK(extra && guardedStep(world, next, player, -2.0f, 2.0f, 0.5f) == Result::Paused &&
		world.stepCount() == 3, "multiple dynamic bodies unsupported");
	CHECK(world.removeSphere(extra) && world.setSphereVelocity(player, {0.0f, 1.0f, 0.0f}) &&
		guardedStep(world, next, player, -2.0f, 2.0f, 0.5f) == Result::Paused, "vertical movement unsupported");
	SimulationWorld gravity(3, 0.25f, {0.0f, -1.0f, 0.0f});
	Chunk gravityChunk = makeChunk(20.0f);
	const BodyId falling = gravity.addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f});
	CHECK(falling && load(gravity, gravityChunk) &&
		guardedStep(gravity, gravityChunk, falling, -2.0f, 2.0f, 0.5f) == Result::Paused && gravity.stepCount() == 0,
		"gravity unsupported");
	SimulationWorld crowded(17, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk crowdedChunk = makeChunk(20.0f);
	const BodyId crowdedPlayer = crowded.addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f});
	CHECK(crowdedPlayer && load(crowded, crowdedChunk), "crowded setup");
	for (int i = 0; i < 14; ++i)
		CHECK(crowded.addSphere({{50.0f + i * 2.0f, 2.0f, 0.0f}, {}, 0.5f, true}), "extra static body added");
	CHECK(guardedStep(crowded, crowdedChunk, crowdedPlayer, -2.0f, 2.0f, 0.5f) == Result::Paused &&
		crowded.stepCount() == 0, "truncated snapshots fail closed");
	SimulationWorld floor(3, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk floorChunk = makeChunk(20.0f);
	const BodyId floorPlayer = floor.addSphere({{0.0f, 0.5f, 0.0f}, {}, 0.5f});
	CHECK(floorPlayer && load(floor, floorChunk) &&
		guardedStep(floor, floorChunk, floorPlayer, -2.0f, 2.0f, 0.5f) == Result::Paused &&
		floor.stepCount() == 0, "floor contact unsupported");
	std::cout << "Simulation chunk guard checks passed.\n";
	return 0;
}
