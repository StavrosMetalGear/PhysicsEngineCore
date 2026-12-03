#include "simulation_open_world_slice.h"

#include <iostream>

int main()
{
	physics::experimental::SimulationWorld world(5, 0.125f, {0, -8, 0});
	simulation_open_world_slice::Map map;
	if (!simulation_open_world_slice::runPath(world, map)) return 1;
	std::cout << "Sphere crossed two host-managed areas and contacted both walls.\n";
	return 0;
}
