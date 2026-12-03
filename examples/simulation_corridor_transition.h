#pragma once

#include "simulation_box_chunks.h"

namespace simulation_corridor_transition {

using namespace physics::experimental;
using simulation_box_chunks::Chunk;
using simulation_box_chunks::Result;

struct Scene {
	Chunk west{{StaticBox{{-1, 0, 1.5f}, {1, 3, 2}}, StaticBox{{0, 0, -2}, {4, 3, -1.5f}}}};
	Chunk east{{StaticBox{{7, 0, -1}, {7.5f, 3, 1}}, StaticBox{{4, 0, -2}, {8, 3, -1.5f}}}};
	BodyId player = invalidBodyId;
	SimulationWorld* owner = nullptr;
};

enum class StepResult { Paused, Stepped, StepFailed };

inline bool ready(const SimulationWorld& world, const Scene& scene)
{
	SphereBody player{};
	return scene.owner == &world && world.getSphere(scene.player, player) && !player.isStatic &&
		simulation_box_chunks::active(world, scene.west) && simulation_box_chunks::active(world, scene.east);
}

inline StepResult step(SimulationWorld& world, const Scene& scene)
{
	if (!ready(world, scene)) return StepResult::Paused;
	return world.step() ? StepResult::Stepped : StepResult::StepFailed;
}

inline Result stageEast(SimulationWorld& world, Scene& scene)
{
	SphereBody player{};
	if (scene.owner != &world || !world.getSphere(scene.player, player) || player.isStatic ||
		!simulation_box_chunks::active(world, scene.west)) return Result::InvalidMapping;
	return simulation_box_chunks::load(world, scene.east);
}

inline Result retireWest(SimulationWorld& world, Scene& scene)
{
	if (!ready(world, scene)) return Result::InvalidMapping;
	return simulation_box_chunks::unload(world, scene.west);
}

}
