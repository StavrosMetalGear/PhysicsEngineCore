#pragma once

#include "simulation_chunks.h"

namespace simulation_chunk_boundary {

using namespace physics::experimental;
using namespace simulation_chunks;

struct Scenario {
	SimulationWorld world{5, 0.25f, {0.0f, 0.0f, 0.0f}};
	Chunk first{{SphereBody{{1.0f, 2.0f, 0.0f}, {}, 0.5f, true},
		SphereBody{{1.0f, 2.0f, 4.0f}, {}, 0.5f, true}}};
	Chunk second{{SphereBody{{4.0f, 2.0f, 0.0f}, {}, 0.5f, true},
		SphereBody{{4.0f, 2.0f, 4.0f}, {}, 0.5f, true}}};
	BodyId player = invalidBodyId;
	BodyId blocker = invalidBodyId;

	bool initialize()
	{
		player = world.addSphere({{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
		blocker = world.addSphere({{20.0f, 2.0f, 0.0f}, {}, 0.5f, true});
		return player != invalidBodyId && blocker != invalidBodyId && load(world, first);
	}

	bool tryTransition()
	{
		return switchChunk(world, first, second);
	}
};

}
