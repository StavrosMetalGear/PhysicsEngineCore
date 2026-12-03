#include "simulation_box_chunks.h"

#include <iostream>

int main()
{
	using namespace physics::experimental;
	using namespace simulation_box_chunks;
	Chunk first{{StaticBox{{2, 0, 1}, {3, 3, 2}}, StaticBox{{2, 0, -2}, {3, 3, -1}}}};
	Chunk second{{StaticBox{{6, 0, 1}, {7, 3, 2}}, StaticBox{{6, 0, -2}, {7, 3, -1}}}};
	SimulationWorld world(5, 0.25f, {});
	const BodyId player = world.addSphere({{0, 2, 0}, {4, 0, 0}, 0.5f});
	if (!player || load(world, first) != Result::Success) return 1;
	const auto oldIds = first.ids;
	for (int tick = 0; tick < 4; ++tick) if (!world.step()) return 1;
	SphereBody body{}; StaticBox old{};
	if (!world.getSphere(player, body) || body.position[0] != 4 || world.stepCount() != 4 ||
		transition(world, first, second) != Result::Success || !active(world, second) ||
		world.getStaticBox(oldIds[0], old)) return 1;
	for (int tick = 0; tick < 4; ++tick) if (!world.step()) return 1;
	if (!world.getSphere(player, body) || body.position[0] != 8 || world.stepCount() != 8 ||
		transition(world, second, first) != Result::Success || first.ids[0] == oldIds[0] || !active(world, first)) return 1;
	std::cout << "Host transitioned static wall groups between fixed ticks.\n";
	return 0;
}
