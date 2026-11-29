#include "experimental/SimulationWorld.h"

#include <iostream>

int main()
{
	using namespace physics::experimental;
	SimulationWorld world(2, 0.125f, {0.0f, -8.0f, 0.0f}, 1, 0.5f, 2.0f);
	const BodyId falling = world.addSphere({{0.0f, 1.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId resting = world.addSphere({{4.0f, 0.625f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	if (falling == invalidBodyId || resting == invalidBodyId) return 1;

	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step()) return 1;
	}
	SphereBody fallingState{}, restingState{};
	if (!world.getSphere(falling, fallingState) || !world.getSphere(resting, restingState) ||
		fallingState.position[1] != 0.5f || fallingState.velocity[1] != 2.0f ||
		restingState.position[1] != 0.5f || restingState.velocity[1] != 0.0f) return 1;
	std::cout << "Fast impact bounced at " << fallingState.velocity[1] << " m/s; slow impact rested.\n";

	for (int tick = 0; tick < 3; ++tick) {
		if (!world.step()) return 1;
	}
	if (!world.getSphere(falling, fallingState) || !world.getSphere(resting, restingState) ||
		fallingState.position[1] != 0.5f || fallingState.velocity[1] != 0.0f ||
		restingState.position[1] != 0.5f || restingState.velocity[1] != 0.0f || world.stepCount() != 7) return 1;
	std::cout << "Both spheres rest after the slower impact.\n";
	return 0;
}
