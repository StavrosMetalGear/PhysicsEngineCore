#include "examples/simulation_player_respawn.h"
#include "examples/simulation_player_obstacle.h"

#include <filesystem>
#include <iostream>

using namespace physics::experimental;
using namespace simulation_player;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(3, 0.125f, {0, -8, 0}, 4); Recording recording(world.configuration());
	auto add = [&](SphereBody body) {
		simulation_replay::Event e; e.action = simulation_replay::Action::Add; e.tick = world.stepCount(); e.body = body;
		e.id = world.addSphere(body); recording.append(e, world); return e.id;
	};
	PlayerMapping player{&world, add({{-3, 0.5f, 1}, {}, 0.5f})};
	const SphereBody blocking{{1, 0.5f, 2}, {}, 0.5f, true};
	Obstacle obstacle{&world, blocking, add(blocking)};
	Course course(world, player.id);
	CHECK(course.tick(world, 0, 0, false, &Recording::observe, &recording).result == Result::Stepped && course.progress() == 1, "checkpoint reached");
	SphereBody before{}, after{}; CHECK(world.getSphere(player.id, before), "player exists");
	const auto original = player.id; const auto tick = world.stepCount(); const auto count = recording.size();
	CHECK(respawn(world, player, course, recording) == RespawnResult::Blocked && player.id == original && course.progress() == 1 &&
		world.stepCount() == tick && recording.size() == count && world.getSphere(original, after) && before.position == after.position &&
		before.velocity == after.velocity && world.bodyCount() == 2, "touching spawn blocks without mutation");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Removed, "remove blocker");
	CHECK(respawn(world, player, course, recording) == RespawnResult::Respawned && player.id != original && course.progress() == 0 &&
		world.stepCount() == tick && world.bodyCount() == 1 && world.getSphere(player.id, after) && after.position == playerSpawn.position &&
		after.velocity == playerSpawn.velocity && !world.getSphere(original, before), "staged replacement resets course and invalidates old ID");
	CHECK(course.tick(world, 0, 0, false, &Recording::observe, &recording).result == Result::Stepped && course.progress() == 0,
		"course uses new player ID");
	const auto count2 = recording.size(); PlayerMapping stale{&world, original};
	CHECK(respawn(world, stale, course, recording) == RespawnResult::Stale && recording.size() == count2 && world.bodyCount() == 1,
		"stale mapping rejected");
	CHECK(respawn(world, player, course, recording) == RespawnResult::Respawned && player.id != original &&
		world.bodyCount() == 1 && course.progress() == 0, "current player is ignored in spawn overlap test");
	SimulationWorld other(3, 0.125f, {}); PlayerMapping wrong{&other, player.id};
	const auto count3 = recording.size();
	CHECK(respawn(world, wrong, course, recording) == RespawnResult::WrongWorld && recording.size() == count3,
		"wrong world rejected");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Blocked, "respawned player blocks obstacle restoration");
	const auto root = std::filesystem::temp_directory_path(); std::filesystem::path dir;
	for (int i = 0; i < 1000; ++i) { auto p = root / ("physics-respawn-" + std::to_string(i)); std::error_code ec;
		if (std::filesystem::create_directory(p, ec)) { dir = p; break; } }
	CHECK(!dir.empty(), "temporary directory");
	struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{dir};
	std::string error; const auto path = dir / "respawn.txt";
	CHECK(recording.save(path, error) && !recording.save(path, error), "recorded commands and snapshots verified without overwrite");
	simulation_replay::Log log; CHECK(simulation_replay::readFile(path, log, error), "readback");
	CHECK(log.events[count].action == simulation_replay::Action::Remove && log.events[count].id != original &&
		log.events[count + 1].action == simulation_replay::Action::Add && log.events[count + 1].id != original &&
		log.events[count + 2].action == simulation_replay::Action::Remove && log.events[count + 2].id == original &&
		log.events[count + 1].tick == tick && log.events[count + 2].tick == tick, "obstacle removal then staged add and old removal");
	SimulationWorld limited(1, 0.125f, {}); Recording limitedRecording(limited.configuration());
	simulation_replay::Event e; e.action = simulation_replay::Action::Add; e.body = playerSpawn; e.id = limited.addSphere(e.body); limitedRecording.append(e, limited);
	PlayerMapping held{&limited, e.id}; Course limitedCourse(limited, held.id);
	CHECK(respawn(limited, held, limitedCourse, limitedRecording) == RespawnResult::AddFailed && held.id == e.id &&
		limited.bodyCount() == 1 && limited.stepCount() == 0 && limitedRecording.size() == 2, "capacity failure preserves player");
	CHECK(limitedRecording.save(dir / "capacity.txt", error), "failed add is replayable");
	SimulationWorld fullWorld(2, 0.125f, {}); Recording full(fullWorld.configuration());
	e.body = playerSpawn; e.id = fullWorld.addSphere(e.body); full.append(e, fullWorld);
	PlayerMapping fullPlayer{&fullWorld, e.id}; Course fullCourse(fullWorld, e.id);
	simulation_replay::Event step; step.action = simulation_replay::Action::Step;
	for (std::size_t i = 1; i < Recording::eventLimit - 2; ++i) { step.tick = fullWorld.stepCount(); step.success = fullWorld.step(); full.append(step, fullWorld); }
	CHECK(full.room(2) && !full.room(3) && respawn(fullWorld, fullPlayer, fullCourse, full) == RespawnResult::RecordingFull &&
		fullPlayer.id == e.id && fullWorld.bodyCount() == 1 && full.good(), "reserve rollback capacity before mutation");
	std::cout << "Player respawn checks passed.\n";
	return 0;
}
