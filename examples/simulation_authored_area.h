#pragma once

#include "simulation_box_chunks.h"

namespace simulation_authored_area {

using namespace physics::experimental;
using simulation_box_chunks::Chunk;
using simulation_box_chunks::Result;

struct Area {
	Chunk nearWalls{{StaticBox{{3, 0, -1}, {3.5f, 3, 1}}, StaticBox{{-1, 0, 3}, {4, 3, 3.5f}}}};
	Chunk farWalls{{StaticBox{{-1, 0, -3.5f}, {4, 3, -3}}, StaticBox{{-2, 0, -3}, {-1.5f, 3, 3}}}};
	SphereBody spawn{{0, 0.5f, 0}, {2, 0, 0}, 0.5f};
	BodyId player = invalidBodyId;
	SimulationWorld* owner = nullptr;
};

enum class SetupResult { Success, InvalidState, Capacity, InvalidPlayer, GeometryFailure };

inline bool active(const SimulationWorld& world, const Area& area)
{
	SphereBody player{};
	return area.owner == &world && area.player != invalidBodyId && world.getSphere(area.player, player) && !player.isStatic &&
		simulation_box_chunks::active(world, area.nearWalls) && simulation_box_chunks::active(world, area.farWalls);
}

inline SetupResult setup(SimulationWorld& world, Area& area)
{
	if (area.owner != nullptr || area.player != invalidBodyId || !simulation_box_chunks::inactive(area.nearWalls) ||
		!simulation_box_chunks::inactive(area.farWalls) || world.bodyCount() != 0) return SetupResult::InvalidState;
	if (world.configuration().capacity < 5) return SetupResult::Capacity;
	if (area.spawn.isStatic) return SetupResult::InvalidPlayer;
	const BodyId player = world.addSphere(area.spawn);
	if (player == invalidBodyId) return SetupResult::InvalidPlayer;
	try {
		if (simulation_box_chunks::load(world, area.nearWalls) != Result::Success) {
			world.removeSphere(player);
			return SetupResult::GeometryFailure;
		}
		if (simulation_box_chunks::load(world, area.farWalls) != Result::Success) {
			simulation_box_chunks::unload(world, area.nearWalls);
			world.removeSphere(player);
			return SetupResult::GeometryFailure;
		}
	} catch (...) {
		if (simulation_box_chunks::active(world, area.nearWalls)) simulation_box_chunks::unload(world, area.nearWalls);
		world.removeSphere(player);
		throw;
	}
	area.player = player;
	area.owner = &world;
	return SetupResult::Success;
}

inline bool teardown(SimulationWorld& world, Area& area)
{
	if (!active(world, area)) return false;
	simulation_box_chunks::unload(world, area.nearWalls);
	simulation_box_chunks::unload(world, area.farWalls);
	world.removeSphere(area.player);
	area.player = invalidBodyId;
	area.owner = nullptr;
	return true;
}

}
