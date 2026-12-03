#include "examples/simulation_area_controller.h"
#include "examples/simulation_corridor_transition.h"

#include <iostream>
#include <limits>

using namespace simulation_area_controller;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

static bool same(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius && a.mass == b.mass && a.isStatic == b.isStatic;
}

int main()
{
	SimulationWorld world(5, 0.125f, {0, -8, 0}); simulation_corridor_transition::Scene scene;
	const BodyId player = world.addSphere({{0, 0.5f, 0}, {}, 0.5f});
	CHECK(player && simulation_box_chunks::load(world, scene.west) == Result::Success, "source load");
	Controller c(world, player, scene.west, scene.east);
	SphereBody before{}, after{};
	CHECK(world.getSphere(player, before) && c.tick(0, 2) == TickResult::PausedMissingGeometry && world.stepCount() == 0 &&
		world.getSphere(player, after) && same(before, after), "missing destination pauses without applying command");
	CHECK(c.tick(std::numeric_limits<float>::quiet_NaN(), 0) == TickResult::InvalidCommand && c.tick(2.01f, 0) == TickResult::InvalidCommand &&
		world.getSphere(player, after) && same(before, after), "invalid command unchanged");
	CHECK(c.stageDestination() == Result::Success && world.bodyCount() == 5 && c.stageDestination() == Result::InvalidMapping, "destination staged once");
	BoxSnapshot boxes[4]{}; std::size_t count = 0;
	CHECK(world.copyStaticBoxes(boxes, 4, count) && count == 4 && boxes[1].id == scene.west.ids[1] && boxes[2].id == scene.east.ids[0], "stage before source removal");
	for (int i = 0; i < 4; ++i) CHECK(c.tick(0, 2) == TickResult::Stepped, "west steps");
	CHECK(world.getSphere(player, after) && after.position[2] == 1 && after.velocity[2] == 0, "west touching contact");
	for (int i = 0; i < 4; ++i) CHECK(c.tick(0, -2) == TickResult::Stepped, "move to corridor");
	for (int i = 0; i < 26; ++i) {
		CHECK(c.tick(2, 0) == TickResult::Stepped && simulation_box_chunks::active(world, scene.west) &&
			simulation_box_chunks::active(world, scene.east), "both groups remain active");
		if (i == 15) CHECK(world.getSphere(player, after) && after.position[0] == 4, "boundary crossing");
	}
	CHECK(world.getSphere(player, after) && after.position[0] == 6.5f && after.velocity[0] == 0 && world.stepCount() == 34, "east wall");
	CHECK(world.removeStaticBox(scene.east.ids[0]) && c.tick(0, 0) == TickResult::InvalidState && world.stepCount() == 34,
		"stale destination rejects tick");

	SimulationWorld blocked(5, 0.125f, {}); simulation_corridor_transition::Scene b;
	const BodyId blocker = blocked.addSphere({{6.5f, 0.5f, 0}, {}, 0.5f});
	CHECK(blocker && simulation_box_chunks::load(blocked, b.west) == Result::Success, "blocker setup");
	Controller bc(blocked, blocker, b.west, b.east);
	CHECK(bc.stageDestination() == Result::Blocked && bc.tick(2, 0) == TickResult::PausedMissingGeometry && blocked.bodyCount() == 3,
		"touch blocks activation");
	CHECK(blocked.setSpherePosition(blocker, {0, 0.5f, 0}), "move blocker");
	b.east.boxes[1].maximum[0] = b.east.boxes[1].minimum[0];
	CHECK(bc.stageDestination() == Result::InvalidGeometry && blocked.bodyCount() == 3 && simulation_box_chunks::active(blocked, b.west), "invalid second box rollback");
	b.east.boxes[1].maximum[0] = 8;
	CHECK(bc.stageDestination() == Result::Success && b.east.ids[0] == 5 && bc.tick(0, 0) == TickResult::Stepped, "retry consumes staged ID");
	SimulationWorld small(4, 0.125f, {}); simulation_corridor_transition::Scene s;
	const BodyId id = small.addSphere({{0, 0.5f, 0}, {}, 0.5f});
	CHECK(id && simulation_box_chunks::load(small, s.west) == Result::Success, "capacity setup");
	Controller sc(small, id, s.west, s.east);
	CHECK(sc.stageDestination() == Result::Capacity && sc.tick(0, 0) == TickResult::PausedMissingGeometry && simulation_box_chunks::active(small, s.west), "capacity preserves source");
	CHECK(small.removeSphere(id) && sc.tick(0, 0) == TickResult::InvalidState && sc.stageDestination() == Result::InvalidMapping, "stale player");

	SimulationWorld failing(5, 1, {0, 0, 0}); simulation_corridor_transition::Scene f;
	const float max = std::numeric_limits<float>::max();
	const BodyId fast = failing.addSphere({{max, 0.5f, 0}, {}, 0.5f});
	CHECK(fast && simulation_box_chunks::load(failing, f.west) == Result::Success, "failure source");
	Controller fc(failing, fast, f.west, f.east);
	CHECK(fc.stageDestination() == Result::Success && failing.setSphereVelocity(fast, {0, max, 0}) && failing.step(), "failure preparation");
	CHECK(failing.getSphere(fast, before) && fc.tick(1, 0) == TickResult::StepFailed && failing.getSphere(fast, after) &&
		failing.stepCount() == 1 && after.position == before.position && after.velocity[0] == 1 && after.velocity[1] == max,
		"failed step retains preceding velocity command");
	CHECK(failing.setSphereVelocity(fast, {}) && fc.tick(0, 0) == TickResult::Stepped && failing.stepCount() == 2, "failed-step recovery");
	std::cout << "Area controller checks passed.\n";
	return 0;
}
