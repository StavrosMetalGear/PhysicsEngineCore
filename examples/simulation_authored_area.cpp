#include "simulation_authored_area.h"

#include <iostream>

int main()
{
	using namespace physics::experimental;
	using namespace simulation_authored_area;
	SimulationWorld world(5, 0.125f, {0, -8, 0});
	Area area;
	if (setup(world, area) != SetupResult::Success) return 1;
	for (int tick = 0; tick < 10; ++tick) if (!world.step()) return 1;
	SphereBody player{};
	if (!world.getSphere(area.player, player) || player.position[0] != 2.5f || player.position[1] != 0.5f ||
		player.velocity[0] != 0 || player.velocity[1] != 0 || world.stepCount() != 10) return 1;
	if (!world.setSphereVelocity(area.player, {0, 0, 2})) return 1;
	for (int tick = 0; tick < 10; ++tick) if (!world.step()) return 1;
	if (!world.getSphere(area.player, player) || player.position[2] != 2.5f || player.velocity[2] != 0 ||
		world.stepCount() != 20 || !teardown(world, area) || world.bodyCount() != 0) return 1;
	std::cout << "Authored test area: sphere moved along the floor and stopped at two walls.\n";
	return 0;
}
