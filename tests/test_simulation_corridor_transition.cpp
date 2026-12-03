#include "examples/simulation_corridor_transition.h"

#include <iostream>
#include <limits>

using namespace simulation_corridor_transition;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

static bool same(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius && a.mass == b.mass && a.isStatic == b.isStatic;
}

int main()
{
	SimulationWorld world(5, 0.125f, {0, -8, 0}); Scene scene; scene.owner = &world;
	scene.player = world.addSphere({{0, 0.5f, 0}, {0, 0, 2}, 0.5f});
	CHECK(scene.player && simulation_box_chunks::load(world, scene.west) == Result::Success, "source load");
	SphereBody before{}, after{};
	CHECK(world.getSphere(scene.player, before) && step(world, scene) == StepResult::Paused && world.stepCount() == 0 &&
		world.getSphere(scene.player, after) && same(before, after), "missing destination pauses without mutation");
	CHECK(retireWest(world, scene) == Result::InvalidMapping && simulation_box_chunks::active(world, scene.west), "source cannot retire before destination");
	const auto old = scene.west.ids;
	CHECK(stageEast(world, scene) == Result::Success && ready(world, scene) && world.bodyCount() == 5, "both groups staged together");
	BoxSnapshot boxes[4]{}; std::size_t n = 0;
	CHECK(world.copyStaticBoxes(boxes, 4, n) && n == 4 && boxes[0].id == old[0] && boxes[1].id == old[1] &&
		boxes[2].id == scene.east.ids[0] && boxes[3].id == scene.east.ids[1], "source precedes destination");
	for (int i = 0; i < 4; ++i) CHECK(step(world, scene) == StepResult::Stepped, "west contact step");
	CHECK(world.getSphere(scene.player, after) && after.position[2] == 1 && after.velocity[2] == 0, "west wall contact");
	CHECK(world.setSphereVelocity(scene.player, {0, 0, -2}), "steer away");
	for (int i = 0; i < 4; ++i) CHECK(step(world, scene) == StepResult::Stepped, "return to opening");
	CHECK(world.setSphereVelocity(scene.player, {2, 0, 0}), "move through opening");
	for (int i = 0; i < 26; ++i) {
		CHECK(ready(world, scene) && step(world, scene) == StepResult::Stepped && simulation_box_chunks::active(world, scene.west), "both groups remain active through crossing");
		if (i == 15) CHECK(world.getSphere(scene.player, after) && after.position[0] == 4, "crossed boundary through opening");
	}
	CHECK(world.getSphere(scene.player, after) && after.position[0] == 6.5f && after.velocity[0] == 0, "east wall contact");
	CHECK(retireWest(world, scene) == Result::Success && step(world, scene) == StepResult::Paused && world.stepCount() == 34,
		"retire source only after staging and pause before further step");
	StaticBox box{}; CHECK(!world.getStaticBox(old[0], box) && simulation_box_chunks::active(world, scene.east), "old IDs stale");

	SimulationWorld blocked(5, 0.125f, {}); Scene b; b.owner = &blocked;
	b.player = blocked.addSphere({{6.5f, 0.5f, 0}, {}, 0.5f});
	CHECK(b.player && simulation_box_chunks::load(blocked, b.west) == Result::Success &&
		stageEast(blocked, b) == Result::Blocked && step(blocked, b) == StepResult::Paused &&
		simulation_box_chunks::active(blocked, b.west) && blocked.stepCount() == 0 && blocked.bodyCount() == 3, "touch blocks and pauses");
	CHECK(blocked.setSpherePosition(b.player, {0, 0.5f, 0}), "move blocker");
	b.east.boxes[1].maximum[0] = b.east.boxes[1].minimum[0];
	CHECK(stageEast(blocked, b) == Result::InvalidGeometry && step(blocked, b) == StepResult::Paused && blocked.bodyCount() == 3 &&
		simulation_box_chunks::active(blocked, b.west), "partial invalid stage rolls back");
	b.east.boxes[1].maximum[0] = 8;
	CHECK(stageEast(blocked, b) == Result::Success && b.east.ids[0] == 5 && b.east.ids[1] == 6 && step(blocked, b) == StepResult::Stepped,
		"recovery after rollback preserves consumed ID");
	CHECK(blocked.removeStaticBox(b.east.ids[0]) && step(blocked, b) == StepResult::Paused && retireWest(blocked, b) == Result::InvalidMapping &&
		simulation_box_chunks::active(blocked, b.west), "stale destination prevents step and retirement");
	SimulationWorld other(5, 0.125f, {});
	CHECK(step(other, b) == StepResult::Paused && stageEast(other, b) == Result::InvalidMapping, "wrong world rejected");
	SimulationWorld small(4, 0.125f, {}); Scene c; c.owner = &small;
	c.player = small.addSphere({{0, 0.5f, 0}, {}, 0.5f});
	CHECK(c.player && simulation_box_chunks::load(small, c.west) == Result::Success && stageEast(small, c) == Result::Capacity &&
		step(small, c) == StepResult::Paused && simulation_box_chunks::active(small, c.west), "capacity pause preserves source");
	SimulationWorld failure(5, 1, {}); Scene f; f.owner = &failure;
	const float max = std::numeric_limits<float>::max();
	f.player = failure.addSphere({{0, 0.5f, 0}, {max, 0, 0}, 0.5f});
	CHECK(f.player && simulation_box_chunks::load(failure, f.west) == Result::Success && stageEast(failure, f) == Result::Success &&
		step(failure, f) == StepResult::Stepped && failure.getSphere(f.player, before), "failure setup");
	CHECK(step(failure, f) == StepResult::StepFailed && failure.stepCount() == 1 && failure.getSphere(f.player, after) && same(before, after) &&
		ready(failure, f), "failed step preserves scene");
	CHECK(failure.setSphereVelocity(f.player, {}) && step(failure, f) == StepResult::Stepped && failure.stepCount() == 2, "failed-step recovery");
	std::cout << "Corridor transition checks passed.\n";
	return 0;
}
