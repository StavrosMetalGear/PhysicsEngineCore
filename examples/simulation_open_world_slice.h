#pragma once

#include "simulation_box_chunks.h"

namespace simulation_open_world_slice {

using namespace physics::experimental;
using simulation_box_chunks::Chunk;
using simulation_box_chunks::Result;

struct Map {
	Chunk west{{StaticBox{{2, 0, -1}, {2.5f, 3, 1}}, StaticBox{{0, 0, 2}, {4, 3, 2.5f}}}};
	Chunk east{{StaticBox{{6, 0, -1}, {6.5f, 3, 1}}, StaticBox{{4, 0, 2}, {8, 3, 2.5f}}}};
};

inline bool runPath(SimulationWorld& world, Map& map)
{
	if (world.bodyCount() != 0 || world.stepCount() != 0) return false;
	const BodyId player = world.addSphere({{0, 0.5f, 0}, {2, 0, 0}, 0.5f});
	if (!player || simulation_box_chunks::load(world, map.west) != Result::Success) return false;
	for (int i = 0; i < 6; ++i) if (!world.step()) return false;
	SphereBody body{};
	if (!world.getSphere(player, body) || body.position[0] != 1.5f || body.position[1] != 0.5f || body.velocity[0] != 0) return false;
	const auto old = map.west.ids;
	if (simulation_box_chunks::transition(world, map.west, map.east) != Result::Success) return false;
	StaticBox box{};
	if (world.getStaticBox(old[0], box) || world.getStaticBox(old[1], box) || !simulation_box_chunks::active(world, map.east)) return false;
	if (!world.setSphereVelocity(player, {2, 0, 0})) return false;
	for (int i = 0; i < 16; ++i) if (!world.step()) return false;
	if (!world.getSphere(player, body) || body.position[0] != 5.5f || body.position[1] != 0.5f || body.velocity[0] != 0 ||
		world.stepCount() != 22) return false;
	return simulation_box_chunks::unload(world, map.east) == Result::Success && world.removeSphere(player) && world.bodyCount() == 0;
}

}
