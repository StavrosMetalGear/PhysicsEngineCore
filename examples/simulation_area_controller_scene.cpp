#include "simulation_area_controller.h"
#include "simulation_corridor_transition.h"

#include <iostream>

int main()
{
	using namespace simulation_area_controller;
	SimulationWorld world(5, 0.125f, {0, -8, 0});
	simulation_corridor_transition::Scene scene;
	const BodyId player = world.addSphere({{0, 0.5f, 0}, {}, 0.5f});
	if (!player || simulation_box_chunks::load(world, scene.west) != Result::Success) return 1;
	Controller controller(world, player, scene.west, scene.east);
	if (controller.tick(0, 2) != TickResult::PausedMissingGeometry || world.stepCount() != 0 ||
		controller.stageDestination() != Result::Success) return 1;
	FullSceneSegmentHit probe{};
	if (!world.queryFullSceneSegment({0, 1, 0}, {0, 1, 3}, probe, player) ||
		probe.kind != FullSceneSegmentHitKind::Box || probe.id != scene.west.ids[0] || probe.fraction != 0.5f) return 1;
	std::size_t overlapCount = 0;
	if (!world.queryBoxesSphere({7, 1, 0}, 0, nullptr, 0, overlapCount) || overlapCount != 1) return 1;
	for (int i = 0; i < 4; ++i) if (controller.tick(0, 2) != TickResult::Stepped) return 1;
	SphereBody body{};
	if (!world.getSphere(player, body) || body.position[2] != 1 || body.velocity[2] != 0) return 1;
	for (int i = 0; i < 4; ++i) if (controller.tick(0, -2) != TickResult::Stepped) return 1;
	for (int i = 0; i < 26; ++i) if (controller.tick(2, 0) != TickResult::Stepped) return 1;
	if (!world.getSphere(player, body) || body.position[0] != 6.5f || body.velocity[0] != 0 || world.stepCount() != 34 ||
		!simulation_box_chunks::active(world, scene.west) || !simulation_box_chunks::active(world, scene.east)) return 1;
	if (simulation_box_chunks::unload(world, scene.west) != Result::Success ||
		simulation_box_chunks::unload(world, scene.east) != Result::Success || !world.removeSphere(player)) return 1;
	std::cout << "Host controller crossed a loaded corridor after staging.\n";
	return 0;
}
