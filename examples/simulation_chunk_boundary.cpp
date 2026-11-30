#include "simulation_chunk_boundary.h"

#include <iostream>

int main()
{
	using namespace simulation_chunk_boundary;
	Scenario scene;
	if (!scene.initialize() || !scene.world.step()) return 1;
	SphereBody player{};
	if (!scene.world.getSphere(scene.player, player) || player.position[0] != 0.0f || player.velocity[0] != 0.0f ||
		scene.tryTransition() || !active(scene.world, scene.first) || scene.world.stepCount() != 1) return 1;
	if (!scene.world.removeSphere(scene.blocker) || !scene.tryTransition() || !active(scene.world, scene.second) ||
		!scene.world.setSphereVelocity(scene.player, {1.0f, 0.0f, 0.0f})) return 1;
	for (int i = 0; i < 16; ++i) if (!scene.world.step()) return 1;
	if (!scene.world.getSphere(scene.player, player) || player.position[0] != 3.0f || player.velocity[0] != 0.0f ||
		scene.world.stepCount() != 17) return 1;
	std::cout << "Host paused on a failed chunk transition, then recovered and hit the next obstacle.\n";
	return 0;
}
