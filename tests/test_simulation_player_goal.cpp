#include "examples/simulation_player_goal.h"
#include "examples/simulation_player_obstacle.h"

#include <filesystem>
#include <iostream>
#include <cmath>
#include <limits>

using namespace physics::experimental;
using namespace simulation_player;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(2, 0.125f, {0, -8, 0}, 4);
	Recording recording(world.configuration());
	auto add = [&](SphereBody body) {
		simulation_replay::Event event; event.action = simulation_replay::Action::Add; event.tick = world.stepCount(); event.body = body;
		event.id = world.addSphere(body); recording.append(event, world); return event.id;
	};
	const BodyId player = add({{0, 0.5f, -2}, {}, 0.5f});
	const SphereBody authored{{0, 0.5f, -4}, {}, 0.5f, true};
	Obstacle obstacle{&world, authored, add(authored)};
	Goal goal(world, player);
	SphereBody before{}, after{}; CHECK(player && obstacle.id && world.getSphere(player, before), "setup");
	CHECK(goal.tick(world, 0, -1, true, &Recording::observe, &recording).result == Result::Paused && !goal.completed() &&
		world.stepCount() == 0 && recording.size() == 2 && world.getSphere(player, after) && before.position == after.position &&
		before.velocity == after.velocity, "paused tick leaves world and goal unchanged");
	CHECK(goal.tick(world, 0, -2, false, &Recording::observe, &recording).result == Result::Rejected &&
		!goal.completed() && recording.size() == 2 && world.stepCount() == 0, "invalid command rejected");
	for (int i = 0; i < 8; ++i)
		CHECK(goal.tick(world, 0, -1, false, &Recording::observe, &recording).result == Result::Stepped && !goal.completed(),
			"obstacle prevents entering goal");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Removed, "remove blocker");
	CHECK(goal.tick(world, 0, -1, false, &Recording::observe, &recording).result == Result::Stepped && !goal.completed(), "advance toward goal");
	CHECK(goal.tick(world, 0, -1, false, &Recording::observe, &recording).result == Result::Stepped && !goal.completed(), "still outside");
	CHECK(goal.tick(world, 0, -1, false, &Recording::observe, &recording).result == Result::Stepped && goal.completed(), "success after step inside goal");
	const auto completedTick = world.stepCount(); const auto completedEvents = recording.size();
	CHECK(goal.tick(world, 1, 0, false, &Recording::observe, &recording).result == Result::Paused &&
		world.stepCount() == completedTick && recording.size() == completedEvents, "completion pauses further commands");
	goal.reset(); CHECK(!goal.completed() && world.stepCount() == completedTick && recording.size() == completedEvents, "reset is host state only");
	CHECK(goal.tick(world, 0, 0, false, &Recording::observe, &recording).result == Result::Stepped && goal.completed(),
		"remaining in goal completes again after next successful step");
	const auto root = std::filesystem::temp_directory_path(); std::filesystem::path dir;
	for (int i = 0; i < 1000; ++i) { auto p = root / ("physics-goal-" + std::to_string(i)); std::error_code ec;
		if (std::filesystem::create_directory(p, ec)) { dir = p; break; } }
	CHECK(!dir.empty(), "temporary directory");
	struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{dir};
	std::string error; const auto path = dir / "goal.txt";
	CHECK(recording.save(path, error) && !recording.save(path, error), "all recorded events and snapshots verified, no overwrite");
	simulation_replay::Log decoded; CHECK(simulation_replay::readFile(path, decoded, error) && decoded.events.size() == recording.size(), "read replay");
	SimulationWorld boundary(1, 0.125f, {}); const BodyId boundaryId = boundary.addSphere({{1, 1, -5}, {}, 0.5f});
	Goal boundaryGoal(boundary, boundaryId);
	CHECK(!boundaryGoal.completed() && boundaryGoal.tick(boundary, 0, 0, true).result == Result::Paused && !boundaryGoal.completed(),
		"no detection before step or while paused");
	CHECK(boundaryGoal.tick(boundary, 0, 0, false).result == Result::Stepped && boundaryGoal.completed(), "closed boundary counts at successful tick");
	SimulationWorld outside(1, 0.125f, {});
	const BodyId outsideId = outside.addSphere({{std::nextafter(1.0f, 2.0f), 1, -5}, {}, 0.5f});
	Goal outsideGoal(outside, outsideId);
	CHECK(outsideGoal.tick(outside, 0, 0, false).result == Result::Stepped && !outsideGoal.completed(), "next float outside boundary is not success");
	boundaryGoal.reset(); CHECK(boundary.removeSphere(boundaryId), "make goal player stale");
	const auto t = boundary.stepCount();
	CHECK(boundaryGoal.tick(boundary, 0, 0, false).result == Result::Rejected && !boundaryGoal.completed() && boundary.stepCount() == t,
		"stale player rejected unchanged");
	SimulationWorld wrong(1, 0.125f, {}); wrong.addSphere({{1, 1, -5}, {}, 0.5f});
	CHECK(boundaryGoal.tick(wrong, 0, 0, false).result == Result::Rejected && wrong.stepCount() == 0, "wrong world rejected");
	SimulationWorld failing(1, 2.0f, {}); const BodyId extreme = failing.addSphere({{0, 2, -5}, {0, std::numeric_limits<float>::max(), 0}, 0.5f});
	Goal failGoal(failing, extreme);
	CHECK(failing.getSphere(extreme, before) && failGoal.tick(failing, 0, 0, false).result == Result::StepFailed &&
		!failGoal.completed() && failing.stepCount() == 0 && failing.getSphere(extreme, after) &&
		after.position == before.position && after.velocity == before.velocity,
		"failed step cannot complete goal");
	CHECK(failing.setSphereVelocity(extreme, {}) && failGoal.tick(failing, 0, 0, false).result == Result::Stepped && failGoal.completed(),
		"successful retry completes goal");
	std::cout << "Goal scenario checks passed.\n";
	return 0;
}
