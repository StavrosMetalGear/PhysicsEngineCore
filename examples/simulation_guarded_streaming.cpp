#include "simulation_chunk_step_guard.h"

#include <iostream>

int main()
{
	using namespace simulation_chunk_step_guard;
	SimulationWorld world(5, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk first{{SphereBody{{-4.0f, 2.0f, 4.0f}, {}, 0.5f, true},
		SphereBody{{-6.0f, 2.0f, 4.0f}, {}, 0.5f, true}}};
	Chunk second{{SphereBody{{8.0f, 2.0f, 4.0f}, {}, 0.5f, true},
		SphereBody{{10.0f, 2.0f, 4.0f}, {}, 0.5f, true}}};
	const BodyId player = world.addSphere({{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId blocker = world.addSphere({{30.0f, 2.0f, 4.0f}, {}, 0.5f, true});
	if (!player || !blocker || !load(world, first)) return 1;
	for (int i = 0; i < 5; ++i)
		if (guardedStep(world, first, player, -4.0f, 2.0f, 0.5f) != Result::Stepped) return 1;
	if (guardedStep(world, first, player, -4.0f, 2.0f, 0.5f) != Result::Paused ||
		world.stepCount() != 5 || switchChunk(world, first, second) || !active(world, first)) return 1;
	if (!world.removeSphere(blocker) || !switchChunk(world, first, second) ||
		guardedStep(world, second, player, 0.0f, 6.0f, 0.5f) != Result::Stepped || world.stepCount() != 6) return 1;
	SphereBody observed{};
	if (!world.getSphere(player, observed) || observed.position[0] != 1.5f) return 1;
	std::cout << "Guard paused before the boundary and resumed after loading.\n";
	return 0;
}
