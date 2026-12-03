#include "experimental/SimulationWorld.h"

#include <iostream>

int main()
{
	using namespace physics::experimental;
	SimulationWorld world(2, 0.125f, {});
	const BodyId wall = world.addStaticBox({{0, 0, -2}, {1, 3, 2}});
	const BodyId player = world.addSphere({{-2, 1, 0}, {2, 0, 0}, 0.5f});
	if (!wall || !player) return 1;
	for (int tick = 0; tick < 8; ++tick) if (!world.step()) return 1;
	SphereBody state{};
	if (!world.getSphere(player, state) || state.position[0] != -0.5f || state.velocity[0] != 0.0f) return 1;
	std::cout << "Sphere stopped at static wall, x=" << state.position[0] << '\n';
	return 0;
}
