#include "experimental/SimulationWorld.h"

#include <iostream>

namespace {

using namespace physics::experimental;

struct Chunk {
	SphereBody obstacle;
	BodyId liveObstacle = invalidBodyId;
};

bool switchChunk(SimulationWorld& world, Chunk& from, Chunk& to)
{
	if (from.liveObstacle == invalidBodyId || to.liveObstacle != invalidBodyId) return false;
	const BodyId added = world.addSphere(to.obstacle);
	if (added == invalidBodyId) return false;
	if (!world.removeSphere(from.liveObstacle)) {
		world.removeSphere(added);
		return false;
	}
	from.liveObstacle = invalidBodyId;
	to.liveObstacle = added;
	return true;
}

bool containsOnly(SimulationWorld& world, const SphereBody& obstacle, BodyId expected)
{
	BodyId matches[2]{};
	std::size_t count = 0;
	return world.querySphere(obstacle.position, 0.0f, matches, 2, count) &&
		count == 1 && matches[0] == expected;
}

}

int main()
{
	using namespace physics::experimental;
	const SphereBody playerBody{{0.0f, 2.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody firstObstacle{{2.0f, 2.0f, 2.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
	const SphereBody secondObstacle{{6.0f, 2.0f, 2.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};

	SimulationWorld full(2, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk blockedFirst{firstObstacle};
	Chunk blockedSecond{secondObstacle};
	const BodyId blockedPlayer = full.addSphere(playerBody);
	blockedFirst.liveObstacle = full.addSphere(blockedFirst.obstacle);
	if (blockedPlayer == invalidBodyId || blockedFirst.liveObstacle == invalidBodyId ||
		switchChunk(full, blockedFirst, blockedSecond) || full.bodyCount() != 2 || full.stepCount() != 0 ||
		blockedSecond.liveObstacle != invalidBodyId || !containsOnly(full, firstObstacle, blockedFirst.liveObstacle)) return 1;

	SimulationWorld world(3, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk first{firstObstacle};
	Chunk second{secondObstacle};
	const BodyId player = world.addSphere(playerBody);
	first.liveObstacle = world.addSphere(first.obstacle);
	const BodyId originalFirst = first.liveObstacle;
	if (player == invalidBodyId || originalFirst == invalidBodyId || !containsOnly(world, firstObstacle, originalFirst)) return 1;
	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step()) return 1;
	}
	SphereBody state{};
	if (!world.getSphere(player, state) || state.position[0] != 4.0f || world.stepCount() != 4 ||
		!switchChunk(world, first, second) || first.liveObstacle != invalidBodyId ||
		world.bodyCount() != 2 || !containsOnly(world, secondObstacle, second.liveObstacle)) return 1;
	const BodyId originalSecond = second.liveObstacle;
	std::size_t count = 99;
	if (world.getSphere(originalFirst, state) ||
		!world.querySphere(firstObstacle.position, 0.0f, nullptr, 0, count) || count != 0) return 1;
	for (int tick = 0; tick < 4; ++tick) {
		if (!world.step()) return 1;
	}
	if (!world.getSphere(player, state) || state.position[0] != 8.0f || world.stepCount() != 8 ||
		!switchChunk(world, second, first) || first.liveObstacle == originalFirst ||
		first.liveObstacle == originalSecond || second.liveObstacle != invalidBodyId ||
		world.getSphere(originalSecond, state) || !containsOnly(world, firstObstacle, first.liveObstacle) ||
		world.bodyCount() != 2 || world.stepCount() != 8) return 1;
	std::cout << "Host switched static chunks at fixed tick boundaries and reloaded with a fresh ID.\n";
	return 0;
}
