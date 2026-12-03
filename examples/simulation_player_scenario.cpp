#include "simulation_player_obstacle.h"
#include "simulation_player_respawn.h"

#include <filesystem>
#include <iostream>
#include <string>

using namespace physics::experimental;
using namespace simulation_player;
#define REQUIRE(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main(int argc, char** argv)
{
	if (argc > 2) { std::cerr << "Usage: simulation_player_scenario [new replay path]\n"; return 1; }
	SimulationWorld world(4, 1.0f / 60.0f, {0, -9.81f, 0}, 4);
	Recording recording(world.configuration());
	auto add = [&](const SphereBody& body) {
		simulation_replay::Event event; event.action = simulation_replay::Action::Add; event.tick = world.stepCount(); event.body = body;
		event.id = world.addSphere(body); recording.append(event, world); return event.id;
	};
	PlayerMapping player{&world, add(playerSpawn)};
	const SphereBody a{{0, 0.8f, -2}, {}, 0.8f, true}, b{{3, 1, 0}, {}, 1, true};
	ObstacleSelection obstacles{{{{&world, a, add(a)}, {&world, b, add(b)}}}};
	Course course(world, player.id);
	REQUIRE(player.id && obstacles.at(0).id && obstacles.at(1).id && recording.good(), "initial scene");
	SphereBody initial{}, observed{};
	REQUIRE(world.getSphere(player.id, initial) && initial.position == playerSpawn.position && world.stepCount() == 0 && recording.size() == 3,
		"initial player, tick and recorded additions");
	REQUIRE(course.tick(world, 1, 0, true, &Recording::observe, &recording).result == Result::Paused &&
		course.tick(world, 2, 0, false, &Recording::observe, &recording).result == Result::Rejected &&
		world.stepCount() == 0 && recording.size() == 3 && world.getSphere(player.id, observed) && observed.position == initial.position &&
		observed.velocity == initial.velocity, "paused and invalid input preserve state");
	auto move = [&](int x, int z, int count) {
		for (int i = 0; i < count; ++i) {
			if (!recording.room(2)) return false;
			const auto result = course.tick(world, x, z, false, &Recording::observe, &recording);
			if (result.result != Result::Stepped || !recording.good()) return false;
		}
		return true;
	};
	REQUIRE(move(-1, 0, 60) && world.stepCount() == 60 && course.progress() == 0, "move left toward first checkpoint");
	REQUIRE(move(0, -1, 20) && world.stepCount() == 80 && course.progress() == 1, "first checkpoint reached after successful ticks");
	const BodyId oldObstacle = obstacles.at(0).id;
	REQUIRE(obstacles.toggle(world, recording) == ObstacleResult::Removed && obstacles.at(0).id == invalidBodyId &&
		world.stepCount() == 80 && world.getSphere(obstacles.at(1).id, observed), "remove first obstacle only");
	REQUIRE(move(1, 0, 60) && move(0, -1, 60) && world.stepCount() == 200 && course.progress() == 1 &&
		world.getSphere(player.id, observed) && observed.position[0] > -0.02f && observed.position[0] < 0.02f &&
		observed.position[2] > -2.02f && observed.position[2] < -1.98f, "move into removed obstacle location");
	const auto beforeBlocked = recording.size(); const auto beforeBody = observed;
	REQUIRE(obstacles.toggle(world, recording) == ObstacleResult::Blocked && recording.size() == beforeBlocked &&
		world.stepCount() == 200 && world.getSphere(player.id, observed) && observed.position == beforeBody.position &&
		observed.velocity == beforeBody.velocity && obstacles.at(0).id == invalidBodyId, "blocked restoration preserves state");
	const BodyId oldPlayer = player.id;
	REQUIRE(respawn(world, player, course, recording) == RespawnResult::Respawned && player.id != oldPlayer &&
		course.progress() == 0 && world.stepCount() == 200 && world.getSphere(player.id, observed) &&
		observed.position == playerSpawn.position && !world.getSphere(oldPlayer, initial), "respawn resets course with fresh player ID");
	PlayerMapping stale{&world, oldPlayer}; const auto afterRespawn = recording.size();
	REQUIRE(respawn(world, stale, course, recording) == RespawnResult::Stale && recording.size() == afterRespawn && world.stepCount() == 200,
		"stale player rejected without command");
	REQUIRE(obstacles.toggle(world, recording) == ObstacleResult::Restored && obstacles.at(0).id != oldObstacle &&
		world.stepCount() == 200 && world.bodyCount() == 3, "restore obstacle after respawn");
	REQUIRE(move(0, 0, 1) && world.stepCount() == 201 && course.progress() == 0, "replacement player advances normally");
	std::filesystem::path directory, path;
	struct Cleanup { std::filesystem::path path; ~Cleanup() { if (!path.empty()) { std::error_code ec; std::filesystem::remove_all(path, ec); } } } cleanup;
	if (argc == 2) path = argv[1];
	else {
		const auto root = std::filesystem::temp_directory_path();
		for (int i = 0; i < 1000; ++i) { auto candidate = root / ("physics-player-scenario-" + std::to_string(i)); std::error_code ec;
			if (std::filesystem::create_directory(candidate, ec)) { directory = candidate; break; } }
		REQUIRE(!directory.empty(), "create private temporary directory");
		cleanup.path = directory; path = directory / "scenario.txt";
	}
	std::string error;
	REQUIRE(recording.save(path, error), "exclusive save and full event/snapshot readback: " << error);
	simulation_replay::Log decoded;
	REQUIRE(simulation_replay::readFile(path, decoded, error) && decoded.events.size() == recording.size(), "read verified file");
	REQUIRE(!recording.save(path, error), "existing replay not overwritten");
	simulation_replay::Log unchanged;
	REQUIRE(simulation_replay::readFile(path, unchanged, error) && unchanged.events.size() == decoded.events.size(), "original replay remains readable");
	std::cout << "Scenario passed: checkpoint, blocked restoration, respawn and recovery; " << recording.size() << " events verified.\n";
	return 0;
}
