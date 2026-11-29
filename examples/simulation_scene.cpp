#include "experimental/SimulationWorld.h"

#include <iostream>

int main()
{
	using namespace physics::experimental;
	SimulationWorld world(2, 0.125f, {0.0f, -8.0f, 0.0f}, 4);
	const BodyId player = world.addSphere({{0.0f, 0.5f, 0.0f}, {2.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId obstacle = world.addSphere({{2.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	if (player == invalidBodyId || obstacle == invalidBodyId) return 1;

	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step()) return 1;
	}
	SphereBody state{};
	if (!world.getSphere(player, state) || state.position[0] != 1.0f || state.position[1] != 0.5f ||
		state.velocity[0] != 0.0f || state.velocity[1] != 0.0f) return 1;

	BodyId nearby[2]{};
	std::size_t count = 0;
	if (!world.querySphere(state.position, 0.5f, nearby, 2, count) || count != 2 ||
		nearby[0] != player || nearby[1] != obstacle) return 1;
	if (!world.querySphere(state.position, 0.5f, nearby, 2, count, player) || count != 1 ||
		nearby[0] != obstacle) return 1;

	SphereSegmentHit sight{};
	if (!world.querySegment(state.position, {3.0f, 0.5f, 0.0f}, sight, player) ||
		sight.id != obstacle || sight.fraction != 0.25f) return 1;

	if (!world.removeSphere(obstacle) || world.getSphere(obstacle, state) ||
		!world.setSphereVelocity(player, {2.0f, 0.0f, 0.0f})) return 1;
	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step()) return 1;
	}
	if (!world.getSphere(player, state) || state.position[0] != 2.0f || state.position[1] != 0.5f ||
		!world.querySphere(state.position, 0.5f, nearby, 2, count) || count != 1 || nearby[0] != player) return 1;
	if (!world.querySegment(state.position, {3.0f, 0.5f, 0.0f}, sight, player) ||
		sight.id != invalidBodyId) return 1;

	std::cout << "Player detected and stopped at the obstacle, then moved after its removal.\n";
	return 0;
}
