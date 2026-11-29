#include "experimental/SimulationWorld.h"

#include <array>
#include <cmath>
#include <iostream>

namespace {

bool show(const physics::experimental::SimulationWorld& world, physics::experimental::BodyId player,
	physics::experimental::BodyId obstacle)
{
	using namespace physics::experimental;
	constexpr int width = 21;
	constexpr int height = 7;
	std::array<std::array<char, width>, height> grid{};
	for (auto& row : grid) row.fill(' ');

	SphereSnapshot bodies[2]{};
	std::size_t count = 0;
	if (!world.copySpheres(bodies, 2, count) || count > 2) return false;
	for (std::size_t index = 0; index < count; ++index) {
		const SphereSnapshot& body = bodies[index];
		const int x = static_cast<int>(std::lround(body.body.position[0] * 4.0f));
		const int y = static_cast<int>(std::lround(body.body.position[1] * 4.0f));
		if (x < 0 || x >= width || y < 0 || y >= height) return false;
		grid[height - 1 - y][x] = body.id == player ? 'P' : body.id == obstacle ? 'O' : '?';
	}

	std::cout << "Tick " << world.stepCount() << '\n';
	for (const auto& row : grid) {
		std::cout << '|';
		for (char cell : row) std::cout << cell;
		std::cout << "|\n";
	}
	std::cout << "+---------------------+ floor\n\n";
	return static_cast<bool>(std::cout);
}

}

int main()
{
	using namespace physics::experimental;
	SimulationWorld world(2, 0.125f, {0.0f, -8.0f, 0.0f}, 4);
	const BodyId player = world.addSphere({{0.0f, 0.5f, 0.0f}, {2.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId obstacle = world.addSphere({{2.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	if (player == invalidBodyId || obstacle == invalidBodyId) return 1;

	std::cout << "Scripted side view: P = moving sphere, O = static obstacle (markers not to scale).\n\n";
	if (!show(world, player, obstacle)) return 1;
	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step() || !show(world, player, obstacle)) return 1;
	}
	SphereBody state{};
	if (!world.getSphere(player, state) || state.position[0] != 1.0f || state.position[1] != 0.5f ||
		state.velocity[0] != 0.0f || state.velocity[1] != 0.0f) return 1;

	std::cout << "Obstacle removed; player moves and jumps.\n\n";
	if (!world.removeSphere(obstacle) || !world.setSphereVelocity(player, {2.0f, 0.0f, 0.0f}) ||
		!world.applySphereImpulse(player, {0.0f, 3.0f, 0.0f})) return 1;
	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step() || !show(world, player, obstacle)) return 1;
	}
	if (!world.getSphere(player, state) || world.stepCount() != 8 ||
		state.position[0] != 2.0f || state.position[1] != 0.75f || state.velocity[1] != -1.0f) return 1;
	return 0;
}
