#include "examples/simulation_player_obstacle.h"
#include "examples/simulation_player_policy.h"

#include <filesystem>
#include <iostream>

using namespace physics::experimental;
using namespace simulation_player;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

int main()
{
	SimulationWorld world(3, 0.125f, {0, -8, 0}, 4);
	Recording recording(world.configuration());
	auto add = [&](SphereBody body) {
		simulation_replay::Event event; event.action = simulation_replay::Action::Add; event.tick = world.stepCount(); event.body = body;
		event.id = world.addSphere(body); recording.append(event, world); return event.id;
	};
	const BodyId player = add({{0, 0.5f, 0}, {}, 0.5f});
	const SphereBody a{{2, 0.5f, 0}, {}, 0.5f, true}, b{{-3, 0.5f, 0}, {}, 0.5f, true};
	const BodyId first = add(a), second = add(b);
	ObstacleSelection selection{{{{&world, a, first}, {&world, b, second}}}};
	CHECK(player && first && second && recording.good(), "initial bodies");
	CHECK(selection.selectedIndex() == 0 && !selection.select(2) && !selection.select(static_cast<std::size_t>(-1)) &&
		selection.selectedIndex() == 0 && recording.size() == 3 && world.stepCount() == 0, "invalid selection unchanged");
	CHECK(selection.select(1) && selection.toggle(world, recording) == ObstacleResult::Removed &&
		selection.at(0).id == first && selection.at(1).id == invalidBodyId && world.bodyCount() == 2, "second removed independently");
	CHECK(selection.select(0) && selection.toggle(world, recording) == ObstacleResult::Removed &&
		selection.at(0).id == invalidBodyId && selection.at(1).id == invalidBodyId, "first removed independently");
	CHECK(selection.select(1) && selection.toggle(world, recording) == ObstacleResult::Restored &&
		selection.at(1).id != second && selection.at(0).id == invalidBodyId, "second restored with fresh ID");
	for (int i = 0; i < 4; ++i)
		CHECK(tick(world, player, 1, 0, false, &Recording::observe, &recording).result == Result::Stepped, "move into first location");
	CHECK(selection.select(0), "select first");
	SphereBody before{}, after{}, fixedBefore{}, fixedAfter{};
	CHECK(world.getSphere(player, before) && world.getSphere(selection.at(1).id, fixedBefore), "snapshot before blocked");
	const auto size = recording.size(); const auto tickCount = world.stepCount(); const auto otherId = selection.at(1).id;
	CHECK(selection.toggle(world, recording) == ObstacleResult::Blocked && recording.size() == size && world.stepCount() == tickCount &&
		selection.at(0).id == invalidBodyId && selection.at(1).id == otherId && world.getSphere(player, after) &&
		before.position == after.position && before.velocity == after.velocity && world.getSphere(otherId, fixedAfter) &&
		fixedBefore.position == fixedAfter.position && fixedBefore.velocity == fixedAfter.velocity, "blocked transition leaves both bodies and mapping unchanged");
	for (int i = 0; i < 2; ++i)
		CHECK(tick(world, player, -1, 0, false, &Recording::observe, &recording).result == Result::Stepped, "move clear");
	CHECK(selection.toggle(world, recording) == ObstacleResult::Restored && selection.at(0).id != first &&
		selection.at(1).id == otherId && world.stepCount() == 6, "first recovers without disturbing second");
	const auto newFirst = selection.at(0).id;
	selection.at(0).id = first; const auto staleSize = recording.size();
	CHECK(selection.toggle(world, recording) == ObstacleResult::Stale && selection.at(0).id == first && recording.size() == staleSize &&
		world.getSphere(newFirst, after) && world.getSphere(otherId, fixedAfter), "stale mapping cannot remove either body");
	selection.at(0).id = newFirst;
	SimulationWorld other(3, 0.125f, {}); selection.at(0).owner = &other;
	CHECK(selection.toggle(world, recording) == ObstacleResult::WrongWorld && recording.size() == staleSize &&
		selection.at(0).id == newFirst && world.bodyCount() == 3, "wrong world rejected");
	selection.at(0).owner = &world;
	const auto root = std::filesystem::temp_directory_path(); std::filesystem::path directory;
	for (int i = 0; i < 1000; ++i) { auto p = root / ("physics-obstacles-" + std::to_string(i)); std::error_code ec;
		if (std::filesystem::create_directory(p, ec)) { directory = p; break; } }
	CHECK(!directory.empty(), "temporary directory");
	struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{directory};
	std::string error; const auto path = directory / "replay.txt";
	CHECK(recording.save(path, error) && !recording.save(path, error), "readback verifies all events and frames; exclusive creation");
	simulation_replay::Log decoded; CHECK(simulation_replay::readFile(path, decoded, error) && decoded.events.size() == recording.size(), "read replay");
	CHECK(decoded.events[3].action == simulation_replay::Action::Remove && decoded.events[3].id == second && decoded.events[3].tick == 0 &&
		decoded.events[4].action == simulation_replay::Action::Remove && decoded.events[4].id == first && decoded.events[4].tick == 0 &&
		decoded.events[5].action == simulation_replay::Action::Add && decoded.events[5].id == otherId && decoded.events[5].tick == 0 &&
		decoded.events.back().action == simulation_replay::Action::Add && decoded.events.back().id == newFirst && decoded.events.back().tick == 6,
		"ordered low-level transitions with pre-event ticks");
	SimulationWorld limited(2, 0.125f, {}); Recording limitedRecording(limited.configuration());
	simulation_replay::Event event; event.action = simulation_replay::Action::Add; event.body = a;
	event.id = limited.addSphere(a); limitedRecording.append(event, limited);
	ObstacleSelection limitedSelection{{{{&limited, a, event.id}, {&limited, b, invalidBodyId}}}};
	event.body = {{10, 0.5f, 0}, {}, 0.5f}; event.id = limited.addSphere(event.body); limitedRecording.append(event, limited);
	CHECK(limitedSelection.select(1), "select absent second obstacle");
	const auto held = limitedSelection.at(0).id;
	CHECK(limitedSelection.toggle(limited, limitedRecording) == ObstacleResult::CommandFailed &&
		limitedSelection.at(1).id == invalidBodyId && limitedSelection.at(0).id == held && limited.stepCount() == 0 &&
		limited.bodyCount() == 2 && limitedRecording.size() == 3, "failed add preserves both mappings and world");
	simulation_replay::Event removal; removal.action = simulation_replay::Action::Remove; removal.id = event.id;
	removal.tick = limited.stepCount(); removal.success = limited.removeSphere(event.id); limitedRecording.append(removal, limited);
	CHECK(removal.success && limitedSelection.toggle(limited, limitedRecording) == ObstacleResult::Restored &&
		limitedSelection.at(0).id == held && limited.stepCount() == 0, "retry succeeds after capacity freed");
	CHECK(limitedRecording.save(directory / "failed-add.txt", error), "failed selected add and recovery replay");
	std::cout << "Multi-obstacle selection checks passed.\n";
	return 0;
}
