#include "examples/simulation_player_obstacle.h"
#include "examples/simulation_player_policy.h"

#include <filesystem>
#include <iostream>

using namespace physics::experimental;
using namespace simulation_player;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool same(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius && a.mass == b.mass && a.isStatic == b.isStatic;
}

int main()
{
	SimulationWorld world(2, 0.125f, {0, -8, 0}, 4);
	Recording recording(world.configuration());
	auto add = [&](const SphereBody& body) {
		simulation_replay::Event event; event.action = simulation_replay::Action::Add; event.tick = world.stepCount(); event.body = body;
		event.id = world.addSphere(body); recording.append(event, world); return event.id;
	};
	const BodyId player = add({{0, 0.5f, 0}, {}, 0.5f});
	const SphereBody authored{{2, 0.5f, 0}, {}, 0.5f, true};
	Obstacle obstacle{&world, authored, add(authored)};
	const BodyId original = obstacle.id;
	CHECK(player && original && recording.good(), "initial bodies");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Removed && obstacle.id == invalidBodyId &&
		world.stepCount() == 0 && recording.size() == 3, "remove records one pre-tick command");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Restored && obstacle.id != original &&
		world.stepCount() == 0 && recording.size() == 4, "restore gets new ID without advancing tick");
	CHECK(!world.removeSphere(original), "old ID is stale");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Removed, "remove restored obstacle");
	for (int i = 0; i < 4; ++i)
		CHECK(tick(world, player, 1, 0, false, &Recording::observe, &recording).result == Result::Stepped, "move into cleared location");
	SphereBody before{}, after{}; CHECK(world.getSphere(player, before), "player state");
	const auto count = recording.size(); const auto tickCount = world.stepCount();
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Blocked && recording.size() == count &&
		world.stepCount() == tickCount && world.bodyCount() == 1 && world.getSphere(player, after) && same(before, after),
		"overlap blocks without command or mutation");
	CHECK(tick(world, player, -1, 0, false, &Recording::observe, &recording).result == Result::Stepped, "move away");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Blocked, "still overlapping after one step");
	CHECK(tick(world, player, -1, 0, false, &Recording::observe, &recording).result == Result::Stepped, "move fully clear");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Restored, "restore after moving clear");
	Obstacle stale{&world, authored, original}; const auto staleCount = recording.size();
	CHECK(toggleObstacle(world, stale, recording) == ObstacleResult::Stale && stale.id == original && recording.size() == staleCount,
		"stale mapping rejected unchanged");
	SimulationWorld other(2, 0.125f, {}); Obstacle wrong{&other, authored, obstacle.id};
	CHECK(toggleObstacle(world, wrong, recording) == ObstacleResult::WrongWorld && recording.size() == staleCount,
		"cross-world numeric ID rejected");
	const auto root = std::filesystem::temp_directory_path(); std::filesystem::path directory;
	for (int i = 0; i < 1000; ++i) { auto p = root / ("physics-obstacle-" + std::to_string(i)); std::error_code ec;
		if (std::filesystem::create_directory(p, ec)) { directory = p; break; } }
	CHECK(!directory.empty(), "temporary directory");
	struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{directory};
	std::string error; const auto path = directory / "replay.txt";
	CHECK(recording.save(path, error) && !recording.save(path, error), "readback verifies events and snapshots; no overwrite");
	SimulationWorld touching(2, 0.125f, {}); Recording touchRecording(touching.configuration());
	const SphereBody touchingPlayer{{1, 0.5f, 0}, {}, 0.5f};
	simulation_replay::Event event; event.action = simulation_replay::Action::Add; event.body = touchingPlayer; event.id = touching.addSphere(touchingPlayer);
	touchRecording.append(event, touching); Obstacle touch{&touching, authored, invalidBodyId};
	CHECK(toggleObstacle(touching, touch, touchRecording) == ObstacleResult::Blocked && touching.bodyCount() == 1 && touchRecording.size() == 1,
		"exact touching blocks restoration");
	CHECK(tick(touching, event.id, -1, 0, false, &Recording::observe, &touchRecording).result == Result::Stepped &&
		toggleObstacle(touching, touch, touchRecording) == ObstacleResult::Restored, "moving past touching boundary permits restoration");
	SimulationWorld capacity(1, 0.125f, {}); Recording capacityRecording(capacity.configuration());
	event.body = {{-10, 0.5f, 0}, {}, 0.5f}; event.id = capacity.addSphere(event.body); capacityRecording.append(event, capacity);
	Obstacle cap{&capacity, authored, invalidBodyId};
	CHECK(toggleObstacle(capacity, cap, capacityRecording) == ObstacleResult::CommandFailed && cap.id == invalidBodyId &&
		capacity.bodyCount() == 1 && capacity.stepCount() == 0 && capacityRecording.size() == 2, "capacity failure recorded without mutation");
	SphereBody capacityBefore{}; CHECK(capacity.getSphere(event.id, capacityBefore) && same(capacityBefore, event.body), "failed add preserves occupant");
	simulation_replay::Event removal; removal.action = simulation_replay::Action::Remove; removal.id = event.id;
	removal.tick = capacity.stepCount(); removal.success = capacity.removeSphere(removal.id); capacityRecording.append(removal, capacity);
	CHECK(removal.success && toggleObstacle(capacity, cap, capacityRecording) == ObstacleResult::Restored && cap.id != event.id,
		"free capacity and retry restores with new ID");
	CHECK(capacityRecording.save(directory / "capacity.txt", error), "failed ADD replays");
	SimulationWorld limited(1, 0.125f, {}); Recording full(limited.configuration());
	event.body = authored; event.id = limited.addSphere(authored); full.append(event, limited);
	simulation_replay::Event step; step.action = simulation_replay::Action::Step;
	for (std::size_t i = 1; i < Recording::eventLimit; ++i) { step.tick = limited.stepCount(); step.success = limited.step(); full.append(step, limited); }
	Obstacle held{&limited, authored, event.id};
	CHECK(!full.room(1) && toggleObstacle(limited, held, full) == ObstacleResult::RecordingFull && held.id == event.id &&
		limited.bodyCount() == 1 && full.good(), "full recorder blocks mutation");
	std::cout << "Player obstacle interaction checks passed.\n";
	return 0;
}
