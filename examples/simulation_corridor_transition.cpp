#include "simulation_corridor_transition.h"

#include <iostream>

int main()
{
	using namespace simulation_corridor_transition;
	SimulationWorld world(5, 0.125f, {0, -8, 0});
	Scene scene; scene.owner = &world;
	scene.player = world.addSphere({{0, 0.5f, 0}, {0, 0, 2}, 0.5f});
	if (!scene.player || simulation_box_chunks::load(world, scene.west) != Result::Success ||
		step(world, scene) != StepResult::Paused || world.stepCount() != 0 || stageEast(world, scene) != Result::Success) return 1;
	for (int i = 0; i < 4; ++i) if (step(world, scene) != StepResult::Stepped) return 1;
	SphereBody player{};
	if (!world.getSphere(scene.player, player) || player.position[2] != 1 || player.velocity[2] != 0 ||
		!world.setSphereVelocity(scene.player, {0, 0, -2})) return 1;
	for (int i = 0; i < 4; ++i) if (step(world, scene) != StepResult::Stepped) return 1;
	if (!world.setSphereVelocity(scene.player, {2, 0, 0})) return 1;
	for (int i = 0; i < 26; ++i) if (step(world, scene) != StepResult::Stepped) return 1;
	if (!world.getSphere(scene.player, player) || player.position[0] != 6.5f || player.velocity[0] != 0 ||
		world.stepCount() != 34 || retireWest(world, scene) != Result::Success ||
		step(world, scene) != StepResult::Paused || simulation_box_chunks::unload(world, scene.east) != Result::Success ||
		!world.removeSphere(scene.player) || world.bodyCount() != 0) return 1;
	std::cout << "Crossed a loaded corridor after a pause and contacted both areas.\n";
	return 0;
}
