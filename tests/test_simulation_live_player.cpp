#include "examples/simulation_player_policy.h"
#include "examples/simulation_player_recording.h"

#include <filesystem>
#include <iostream>
#include <limits>

using namespace physics::experimental;
using namespace simulation_player;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(2, 0.125f, {0.0f, -8.0f, 0.0f}, 4);
	Recording recording(world.configuration());
	auto add = [&](SphereBody body) {
		simulation_replay::Event event; event.action = simulation_replay::Action::Add; event.tick = world.stepCount(); event.body = body;
		event.id = world.addSphere(body); recording.append(event, world); return event.id;
	};
	const BodyId player = add({{0, 0.5f, 0}, {}, 0.5f});
	const BodyId obstacle = add({{2, 0.5f, 0}, {}, 0.5f, true});
	CHECK(player && obstacle && recording.good(), "initial bodies");
	SphereBody before{}, after{}; CHECK(world.getSphere(player, before), "player exists");
	CHECK(tick(world, player, 2, 0, false).result == Result::Rejected &&
		tick(world, player, 1, 0, true).result == Result::Paused && world.stepCount() == 0 &&
		world.getSphere(player, after) && before.position == after.position && before.velocity == after.velocity, "invalid and paused leave state unchanged");
	CHECK(tick(world, obstacle, 1, 0, false).result == Result::Rejected, "static body rejected");
	for (int i = 0; i < 4; ++i) {
		const auto result = tick(world, player, 1, 0, false, &Recording::observe, &recording);
		CHECK(result.result == Result::Stepped && result.count == 2 && result.events[0].action == simulation_replay::Action::Velocity &&
			result.events[1].action == simulation_replay::Action::Step && result.events[0].tick == static_cast<unsigned>(i) &&
			result.events[1].tick == static_cast<unsigned>(i), "velocity before step at same pre-tick");
	}
	CHECK(world.getSphere(player, after) && after.position[0] == 1.0f && after.velocity[0] == 0.0f, "obstacle stops player");
	simulation_replay::Event removal; removal.action = simulation_replay::Action::Remove; removal.tick = world.stepCount(); removal.id = obstacle;
	removal.success = world.removeSphere(obstacle); recording.append(removal, world);
	CHECK(removal.success && tick(world, obstacle, 1, 0, false).result == Result::Rejected && world.stepCount() == 4,
		"stale player ID rejected without step");
	CHECK(tick(world, player, -1, 0, false, &Recording::observe, &recording).result == Result::Stepped &&
		world.getSphere(player, after) && after.position[0] == 0.625f, "recovery after obstacle removal");
	CHECK(tick(world, player, 0, 0, false, &Recording::observe, &recording).result == Result::Stepped &&
		world.getSphere(player, after) && after.velocity[0] == 0.0f && after.position[0] == 0.625f, "neutral input stops");
	CHECK(tick(world, player, 1, 1, false, &Recording::observe, &recording).result == Result::Stepped &&
		world.getSphere(player, after) && std::abs(after.velocity[0] - after.velocity[2]) < 0.00001f &&
		std::abs(std::hypot(after.velocity[0], after.velocity[2]) - 3.0f) < 0.00001f, "diagonal normalized");
	const auto root = std::filesystem::temp_directory_path(); std::filesystem::path directory;
	for (int i = 0; i < 1000; ++i) {
		auto candidate = root / ("physics-live-player-" + std::to_string(i)); std::error_code ec;
		if (std::filesystem::create_directory(candidate, ec)) { directory = candidate; break; }
	}
	CHECK(!directory.empty(), "private test directory");
	struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{directory};
	std::string error; const auto path = directory / "replay.txt";
	CHECK(recording.save(path, error), "live commands and every snapshot match file readback");
	CHECK(!recording.save(path, error), "existing replay not overwritten");
	simulation_replay::Log decoded; CHECK(simulation_replay::readFile(path, decoded, error) && decoded.events.size() == recording.size(), "original file intact");
	SimulationWorld failing(1, 2.0f, {}, 1);
	Recording failureRecording(failing.configuration());
	simulation_replay::Event extremeAdd; extremeAdd.action = simulation_replay::Action::Add;
	extremeAdd.body = {{0, 2, 0}, {0, std::numeric_limits<float>::max(), 0}, 0.5f};
	const BodyId extreme = failing.addSphere(extremeAdd.body); extremeAdd.id = extreme;
	failureRecording.append(extremeAdd, failing);
	const auto failure = tick(failing, extreme, 1, 0, false, &Recording::observe, &failureRecording);
	CHECK(failure.result == Result::StepFailed && failure.count == 2 && failing.stepCount() == 0 && failing.getSphere(extreme, after) &&
		after.position[0] == 0.0f && after.position[1] == 2.0f && after.velocity[0] == 3.0f,
		"failed step rolls back but preceding velocity remains");
	simulation_replay::Event recover; recover.action = simulation_replay::Action::Velocity; recover.id = extreme;
	recover.tick = failing.stepCount(); recover.success = failing.setSphereVelocity(extreme, {});
	failureRecording.append(recover, failing);
	CHECK(recover.success && tick(failing, extreme, 0, 0, false, &Recording::observe, &failureRecording).result == Result::Stepped && failing.stepCount() == 1,
		"explicit host recovery before retry");
	CHECK(failureRecording.save(directory / "failure.txt", error), "failed step and recovery replay match snapshots");
	SimulationWorld mismatchWorld(1, 0.125f, {}); Recording mismatch(mismatchWorld.configuration());
	simulation_replay::Event wrong; wrong.action = simulation_replay::Action::Add;
	wrong.body = {{0, 1, 0}, {}, 0.5f}; wrong.id = mismatchWorld.addSphere(wrong.body);
	CHECK(mismatchWorld.setSphereVelocity(wrong.id, {1, 0, 0}), "setup deliberately mismatched snapshot");
	mismatch.append(wrong, mismatchWorld);
	CHECK(!mismatch.save(directory / "mismatch.txt", error), "readback detects mismatched live snapshot");
	CHECK(recording.room(0) && !recording.room(Recording::eventLimit), "recording capacity checked before commands");
	std::cout << "Live player policy checks passed.\n";
	return 0;
}
