#include "examples/simulation_authored_area.h"

#include <iostream>
#include <limits>

using namespace physics::experimental;
using namespace simulation_authored_area;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(5, 0.125f, {0, -8, 0});
	Area area;
	CHECK(setup(world, area) == SetupResult::Success && active(world, area) && world.bodyCount() == 5 && world.stepCount() == 0, "construct area");
	BoxSnapshot boxes[4]{}; std::size_t count = 0;
	CHECK(world.copyStaticBoxes(boxes, 4, count) && count == 4 && boxes[0].id == area.nearWalls.ids[0] &&
		boxes[1].id == area.nearWalls.ids[1] && boxes[2].id == area.farWalls.ids[0] && boxes[3].id == area.farWalls.ids[1], "authored box order");
	CHECK(setup(world, area) == SetupResult::InvalidState && world.bodyCount() == 5, "duplicate setup rejected");
	for (int i = 0; i < 10; ++i) CHECK(world.step(), "step toward first wall");
	SphereBody player{};
	CHECK(world.getSphere(area.player, player) && player.position[0] == 2.5f && player.position[1] == 0.5f &&
		player.velocity[0] == 0 && player.velocity[1] == 0, "first wall and floor contact");
	CHECK(world.setSphereVelocity(area.player, {0, 0, 2}), "host direction change");
	for (int i = 0; i < 10; ++i) CHECK(world.step(), "step toward second wall");
	CHECK(world.getSphere(area.player, player) && player.position[2] == 2.5f && player.velocity[2] == 0, "second wall contact");
	const BodyId oldPlayer = area.player; const auto oldBoxes = area.nearWalls.ids;
	SimulationWorld other(5, 0.125f, {});
	CHECK(!teardown(other, area) && active(world, area), "wrong-world teardown leaves scene intact");
	CHECK(teardown(world, area) && !teardown(world, area) && world.bodyCount() == 0 && world.stepCount() == 20 &&
		!world.getSphere(oldPlayer, player), "teardown stales player");
	StaticBox box{};
	CHECK(!world.getStaticBox(oldBoxes[0], box) && setup(world, area) == SetupResult::Success && area.player > oldPlayer &&
		area.nearWalls.ids[0] > oldBoxes[1] && teardown(world, area), "reload uses fresh IDs");

	SimulationWorld small(4, 0.125f, {}); Area limited;
	CHECK(setup(small, limited) == SetupResult::Capacity && small.bodyCount() == 0 && small.stepCount() == 0 &&
		limited.player == invalidBodyId && !limited.owner, "capacity failure unchanged");
	SimulationWorld invalidWorld(5, 0.125f, {}); Area invalid;
	invalid.farWalls.boxes[1].maximum[0] = invalid.farWalls.boxes[1].minimum[0];
	CHECK(setup(invalidWorld, invalid) == SetupResult::GeometryFailure && invalidWorld.bodyCount() == 0 && invalidWorld.stepCount() == 0 &&
		simulation_box_chunks::inactive(invalid.nearWalls) && simulation_box_chunks::inactive(invalid.farWalls) && !invalid.owner,
		"late invalid geometry rolls back staged scene");
	invalid.farWalls.boxes[1].maximum[0] += 0.5f;
	CHECK(setup(invalidWorld, invalid) == SetupResult::Success && invalid.player == 5 && active(invalidWorld, invalid), "retry consumes fresh IDs after rollback");
	CHECK(invalidWorld.removeStaticBox(invalid.nearWalls.ids[0]) && !teardown(invalidWorld, invalid) && invalidWorld.bodyCount() == 4,
		"stale mapping prevents partial teardown");
	SimulationWorld badPlayerWorld(5, 0.125f, {}); Area badPlayer;
	badPlayer.spawn.radius = std::numeric_limits<float>::quiet_NaN();
	CHECK(setup(badPlayerWorld, badPlayer) == SetupResult::InvalidPlayer && badPlayerWorld.bodyCount() == 0, "invalid player rejected");
	badPlayer.spawn.radius = 0.5f; badPlayer.spawn.position = {3, 0.5f, 0};
	CHECK(setup(badPlayerWorld, badPlayer) == SetupResult::GeometryFailure && badPlayerWorld.bodyCount() == 0 && !badPlayer.owner,
		"overlapping spawn blocks walls and rolls back player");
	badPlayer.spawn.position = {0, 0.5f, 0};
	CHECK(setup(badPlayerWorld, badPlayer) == SetupResult::Success && teardown(badPlayerWorld, badPlayer), "retry after blocked spawn");
	SimulationWorld occupied(5, 0.125f, {}); Area another;
	CHECK(occupied.addSphere({{10, 1, 0}, {}, 0.5f}) && setup(occupied, another) == SetupResult::InvalidState && occupied.bodyCount() == 1,
		"nonempty world rejected");
	std::cout << "Authored area checks passed.\n";
	return 0;
}
