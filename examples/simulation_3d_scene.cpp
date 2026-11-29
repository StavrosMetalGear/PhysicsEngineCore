#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>

namespace {

bool near(float actual, double expected)
{
	return std::fabs(static_cast<double>(actual) - expected) < 1.0e-5;
}

}

int main()
{
	using namespace physics::experimental;
	SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId player = world.addSphere({{-0.25f, 2.875f, -0.25f}, {2.0f, 1.0f, 2.0f}, 0.5f});
	const SphereBody obstacle{{0.25f, 3.5f, 0.5f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
	const BodyId obstacleId = world.addSphere(obstacle);
	if (player == invalidBodyId || obstacleId == invalidBodyId || !world.step()) return 1;

	SphereBody playerState{}, obstacleState{};
	if (!world.getSphere(player, playerState) || !world.getSphere(obstacleId, obstacleState) ||
		!near(playerState.position[0], -1.0 / 12.0) || !near(playerState.position[1], 17.0 / 6.0) ||
		!near(playerState.position[2], -1.0 / 6.0) || !near(playerState.velocity[0], 10.0 / 9.0) ||
		!near(playerState.velocity[1], -7.0 / 9.0) || !near(playerState.velocity[2], 2.0 / 9.0) ||
		obstacleState.position != obstacle.position || obstacleState.velocity != obstacle.velocity) return 1;

	SphereSegmentHit hit{};
	if (!world.querySegment(playerState.position, obstacleState.position, hit, player) ||
		hit.id != obstacleId || !near(hit.fraction, 0.5)) return 1;
	BodyId matches[2]{};
	std::size_t count = 0;
	if (!world.queryAabb(obstacleState.position, obstacleState.position, matches, 2, count) ||
		count != 1 || matches[0] != obstacleId) return 1;
	FloorSegmentHit ground{};
	if (!world.queryFloorSegment(playerState.position,
		{playerState.position[0], -playerState.position[1], playerState.position[2]}, ground) ||
		!ground.hit || !near(ground.fraction, 0.5)) return 1;
	SceneSegmentHit closest{};
	if (!world.querySceneSegment(playerState.position, obstacleState.position, closest, player) ||
		closest.kind != SegmentHitKind::Sphere || closest.id != obstacleId || !near(closest.fraction, 0.5)) return 1;

	std::cout << "3D contact: player position (" << playerState.position[0] << ", " << playerState.position[1]
		<< ", " << playerState.position[2] << "), velocity (" << playerState.velocity[0] << ", "
		<< playerState.velocity[1] << ", " << playerState.velocity[2] << ").\n";
	std::cout << "Segment detected obstacle " << hit.id << " at fraction " << hit.fraction << ".\n";
	std::cout << "Ground probe reached the floor at fraction " << ground.fraction << ".\n";
	return 0;
}
