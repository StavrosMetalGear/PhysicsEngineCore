#include "examples/simulation_chunks.h"

#include <iostream>
#include <limits>

using namespace physics::experimental;
using namespace simulation_chunks;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static Chunk makeChunk(float x)
{
	return {{SphereBody{{x, 2.0f, 2.0f}, {}, 0.5f, true},
		SphereBody{{x, 2.0f, -2.0f}, {}, 0.5f, true}}};
}

int main()
{
	SimulationWorld world(5, 0.25f, {0.0f, 0.0f, 0.0f});
	const BodyId player = world.addSphere({{0.0f, 2.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, 0.5f});
	Chunk first = makeChunk(2.0f), second = makeChunk(6.0f), invalid = makeChunk(10.0f);
	CHECK(player && load(world, first) && active(world, first) && world.bodyCount() == 3, "initial load");
	const auto firstIds = first.ids;
	invalid.bodies[1].radius = -1.0f;
	CHECK(!switchChunk(world, first, invalid) && active(world, first) && !active(world, invalid) &&
		world.bodyCount() == 3 && invalid.ids[0] == invalidBodyId && invalid.ids[1] == invalidBodyId,
		"invalid second body rolls back staged first body");
	CHECK(!load(world, first) && !switchChunk(world, first, first), "duplicate operations rejected");
	CHECK(world.step() && world.step() && world.step() && world.step(), "move to boundary");
	SphereBody body{};
	CHECK(world.getSphere(player, body) && body.position[0] == 4.0f && switchChunk(world, first, second) &&
		!active(world, first) && active(world, second) && !world.getSphere(firstIds[0], body) &&
		!world.getSphere(firstIds[1], body), "transition and stale old IDs");
	const auto secondIds = second.ids;
	CHECK(world.step() && world.step() && world.step() && world.step() &&
		world.getSphere(player, body) && body.position[0] == 8.0f && switchChunk(world, second, first) &&
		first.ids[0] != firstIds[0] && first.ids[1] != firstIds[1] &&
		!world.getSphere(secondIds[0], body) && !world.getSphere(secondIds[1], body), "reload uses fresh ids");
	CHECK(unload(world, first) && !unload(world, first) && world.bodyCount() == 1 &&
		load(world, second) && unload(world, second), "repeated load and unload");

	SimulationWorld small(4, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk smallFirst = makeChunk(2.0f), smallSecond = makeChunk(6.0f);
	CHECK(small.addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f}) && load(small, smallFirst) &&
		!switchChunk(small, smallFirst, smallSecond) && active(small, smallFirst) &&
		small.bodyCount() == 3 && !active(small, smallSecond), "capacity failure preserves old chunk");
	const auto stale = smallFirst.ids;
	smallFirst.ids[1] = smallFirst.ids[0];
	CHECK(!active(small, smallFirst) && !unload(small, smallFirst) && small.bodyCount() == 3 &&
		!switchChunk(small, smallFirst, smallSecond), "duplicate mapping rejected without mutation");
	smallFirst.ids = stale;
	CHECK(small.removeSphere(stale[1]) && !unload(small, smallFirst) &&
		small.getSphere(stale[0], body) && !switchChunk(small, smallFirst, smallSecond),
		"stale mapping rejected before mutation");
	SimulationWorld other(4, 0.25f, {0.0f, 0.0f, 0.0f});
	CHECK(!unload(other, smallFirst) && !active(other, smallFirst), "wrong world rejected");
	Chunk dynamic = makeChunk(4.0f);
	dynamic.bodies[0].isStatic = false;
	CHECK(!load(other, dynamic) && other.bodyCount() == 0, "dynamic chunk body rejected");
	Chunk bad = makeChunk(4.0f);
	bad.bodies[1].position[0] = std::numeric_limits<float>::quiet_NaN();
	CHECK(!load(other, bad) && other.bodyCount() == 0 && bad.ids[0] == invalidBodyId,
		"invalid data rolls back and clears mapping");
	const BodyId afterRollback = other.addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f});
	CHECK(afterRollback == 2, "rollback does not restore identifier history");
	std::cout << "Simulation chunk checks passed.\n";
	return 0;
}
