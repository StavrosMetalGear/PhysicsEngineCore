#include "examples/simulation_open_world_slice.h"

#include <iostream>
#include <limits>

using namespace physics::experimental;
using namespace simulation_open_world_slice;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld path(5, 0.125f, {0, -8, 0}); Map authored;
	CHECK(runPath(path, authored) && path.stepCount() == 22 && path.bodyCount() == 0 &&
		simulation_box_chunks::inactive(authored.west) && simulation_box_chunks::inactive(authored.east), "scripted two-area path");

	SimulationWorld w(5, 0.125f, {}); Map map;
	const BodyId player = w.addSphere({{0, 0.5f, 0}, {}, 0.5f});
	CHECK(player && simulation_box_chunks::load(w, map.west) == Result::Success, "setup");
	const auto original = map.west.ids;
	CHECK(w.setSpherePosition(player, {5.5f, 0.5f, 0}) && simulation_box_chunks::transition(w, map.west, map.east) == Result::Blocked &&
		simulation_box_chunks::active(w, map.west) && simulation_box_chunks::inactive(map.east) && w.bodyCount() == 3 && w.stepCount() == 0,
		"touching blocks transition and preserves old area");
	CHECK(w.setSpherePosition(player, {1, 0.5f, 0}), "move away from blocked activation");
	map.east.boxes[1].maximum[0] = map.east.boxes[1].minimum[0];
	CHECK(simulation_box_chunks::transition(w, map.west, map.east) == Result::InvalidGeometry &&
		simulation_box_chunks::active(w, map.west) && simulation_box_chunks::inactive(map.east) && w.bodyCount() == 3,
		"invalid second box rolls back staged first");
	map.east.boxes[1].maximum[0] = 8;
	CHECK(simulation_box_chunks::transition(w, map.west, map.east) == Result::Success && map.east.ids[0] == 5 && map.east.ids[1] == 6,
		"retry succeeds with fresh IDs");
	StaticBox old{};
	CHECK(!w.getStaticBox(original[0], old) && !w.getStaticBox(original[1], old) &&
		simulation_box_chunks::unload(w, map.east) == Result::Success && w.removeSphere(player), "lifecycle cleanup");

	SimulationWorld small(4, 0.125f, {}); Map limited;
	CHECK(small.addSphere({{0, 0.5f, 0}, {}, 0.5f}) && simulation_box_chunks::load(small, limited.west) == Result::Success &&
		simulation_box_chunks::transition(small, limited.west, limited.east) == Result::Capacity &&
		simulation_box_chunks::active(small, limited.west) && simulation_box_chunks::inactive(limited.east), "capacity failure");
	CHECK(small.removeStaticBox(limited.west.ids[0]) && simulation_box_chunks::transition(small, limited.west, limited.east) == Result::InvalidMapping &&
		small.bodyCount() == 2, "stale source mapping rejected before mutation");

	SimulationWorld failure(5, 1, {}); Map failing;
	const float max = std::numeric_limits<float>::max();
	const BodyId fast = failure.addSphere({{0, 0.5f, 0}, {max, 0, 0}, 0.5f});
	CHECK(fast && simulation_box_chunks::load(failure, failing.west) == Result::Success && failure.step(), "first extreme step");
	SphereBody before{}, after{};
	CHECK(failure.getSphere(fast, before) && !failure.step() && failure.stepCount() == 1 && failure.getSphere(fast, after) &&
		before.position == after.position && before.velocity == after.velocity && simulation_box_chunks::active(failure, failing.west), "failed step preserves state and area");
	CHECK(failure.setSphereVelocity(fast, {}) && failure.step() && failure.stepCount() == 2, "recover by correcting velocity before retry");
	std::cout << "Open-world slice checks passed.\n";
	return 0;
}
