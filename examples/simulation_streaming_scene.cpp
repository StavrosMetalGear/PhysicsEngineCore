#include "simulation_chunks.h"

#include <iostream>

int main()
{
	using namespace physics::experimental;
	using namespace simulation_chunks;
	const SphereBody playerBody{{0.0f, 2.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, 0.5f};
	Chunk first{{SphereBody{{2.0f, 2.0f, 2.0f}, {}, 0.5f, true},
		SphereBody{{2.0f, 2.0f, -2.0f}, {}, 0.5f, true}}};
	Chunk second{{SphereBody{{6.0f, 2.0f, 2.0f}, {}, 0.5f, true},
		SphereBody{{6.0f, 2.0f, -2.0f}, {}, 0.5f, true}}};
	SimulationWorld world(5, 0.25f, {0.0f, 0.0f, 0.0f});
	const BodyId player = world.addSphere(playerBody);
	if (player == invalidBodyId || !load(world, first)) return 1;
	const auto originalFirst = first.ids;
	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step()) return 1;
	}
	SphereBody state{};
	if (!world.getSphere(player, state) || state.position[0] != 4.0f || world.stepCount() != 4 ||
		!switchChunk(world, first, second) || active(world, first) ||
		world.bodyCount() != 3 || !active(world, second) || world.getSphere(originalFirst[0], state)) return 1;
	const auto originalSecond = second.ids;
	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step()) return 1;
	}
	if (!world.getSphere(player, state) || state.position[0] != 8.0f || world.stepCount() != 8 ||
		!switchChunk(world, second, first) || first.ids[0] == originalFirst[0] ||
		first.ids[1] == originalFirst[1] || active(world, second) ||
		world.getSphere(originalSecond[0], state) || !active(world, first) ||
		world.bodyCount() != 3 || world.stepCount() != 8) return 1;
	std::cout << "Host switched static chunks at fixed tick boundaries and reloaded with a fresh ID.\n";
	return 0;
}
