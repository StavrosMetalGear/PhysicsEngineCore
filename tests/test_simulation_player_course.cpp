#include "examples/simulation_player_course.h"
#include "examples/simulation_player_obstacle.h"

#include <cmath>
#include <filesystem>
#include <iostream>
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
	const BodyId player = add({{-3, 0.5f, 1}, {}, 0.5f});
	const SphereBody fixed{{0, 0.5f, 1}, {}, 0.5f, true};
	Obstacle obstacle{&world, fixed, add(fixed)};
	Course course(world, player); SphereBody before{}, after{};
	CHECK(player && obstacle.id && world.getSphere(player, before), "setup");
	CHECK(course.tick(world, 0, 0, true, &Recording::observe, &recording).result == Result::Paused && course.progress() == 0 &&
		world.stepCount() == 0 && recording.size() == 2, "pause does not advance even inside checkpoint");
	CHECK(course.tick(world, 2, 0, false, &Recording::observe, &recording).result == Result::Rejected && course.progress() == 0 &&
		world.getSphere(player, after) && before.position == after.position && before.velocity == after.velocity && recording.size() == 2,
		"invalid input preserves world and progress");
	CHECK(course.tick(world, 0, 0, false, &Recording::observe, &recording).result == Result::Stepped && course.progress() == 1,
		"first checkpoint on successful step");
	for (int i = 0; i < 10; ++i)
		CHECK(course.tick(world, 1, 0, false, &Recording::observe, &recording).result == Result::Stepped && course.progress() == 1, "obstacle blocks route");
	CHECK(world.getSphere(player, after) && after.position[0] == -1.0f, "blocked by obstacle");
	CHECK(toggleObstacle(world, obstacle, recording) == ObstacleResult::Removed, "remove blocker");
	for (int i = 0; i < 11; ++i)
		CHECK(course.tick(world, 1, 0, false, &Recording::observe, &recording).result == Result::Stepped && course.progress() == 1, "move past obstacle");
	for (int i = 0; i < 8; ++i)
		CHECK(course.tick(world, 0, -1, false, &Recording::observe, &recording).result == Result::Stepped, "approach checkpoint two");
	CHECK(course.progress() == 2, "checkpoint two reached");
	for (int i = 0; i < 8; ++i)
		CHECK(course.tick(world, -1, 0, false, &Recording::observe, &recording).result == Result::Stepped, "approach goal X");
	for (int i = 0; i < 8 && !course.completed(); ++i)
		CHECK(course.tick(world, 0, -1, false, &Recording::observe, &recording).result == Result::Stepped, "approach goal Z");
	CHECK(course.completed() && course.progress() == 3, "course completed in order");
	const auto count = recording.size(); const auto tick = world.stepCount();
	CHECK(course.tick(world, 1, 0, false, &Recording::observe, &recording).result == Result::Paused &&
		world.stepCount() == tick && recording.size() == count, "completion stops ticks");
	course.reset(); CHECK(course.progress() == 0 && world.stepCount() == tick && recording.size() == count, "reset is host-only");
	CHECK(course.tick(world, 0, 0, false, &Recording::observe, &recording).result == Result::Stepped && course.progress() == 0,
		"goal visited out of order after reset does not progress");
	const auto root = std::filesystem::temp_directory_path(); std::filesystem::path dir;
	for (int i = 0; i < 1000; ++i) { auto p = root / ("physics-course-" + std::to_string(i)); std::error_code ec;
		if (std::filesystem::create_directory(p, ec)) { dir = p; break; } }
	CHECK(!dir.empty(), "temporary directory");
	struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{dir};
	std::string error; const auto path = dir / "course.txt";
	CHECK(recording.save(path, error) && !recording.save(path, error), "all recorded events and snapshots verified without overwrite");
	simulation_replay::Log decoded; CHECK(simulation_replay::readFile(path, decoded, error) && decoded.events.size() == recording.size(), "read replay");
	SimulationWorld boundary(1, 0.125f, {});
	const BodyId id = boundary.addSphere({{-2, 1, 1}, {}, 0.5f}); Course edge(boundary, id);
	CHECK(edge.tick(boundary, 0, 0, false).result == Result::Stepped && edge.progress() == 1, "first exact boundary counts");
	edge.reset(); CHECK(boundary.setSpherePosition(id, {std::nextafter(-2.0f, 0.0f), 1, 1}) &&
		edge.tick(boundary, 0, 0, false).result == Result::Stepped && edge.progress() == 0, "adjacent float outside first boundary");
	CHECK(boundary.setSpherePosition(id, {3, 1, -2}) && edge.tick(boundary, 0, 0, false).result == Result::Stepped && edge.progress() == 0,
		"later checkpoint visited early ignored");
	CHECK(boundary.setSpherePosition(id, {-3, 1, 1}) && edge.tick(boundary, 0, 0, false).result == Result::Stepped && edge.progress() == 1,
		"first checkpoint reattained");
	CHECK(boundary.setSpherePosition(id, {4, 1, -2}) && edge.tick(boundary, 0, 0, false).result == Result::Stepped && edge.progress() == 2,
		"second boundary counts in order");
	CHECK(boundary.setSpherePosition(id, {1, 1, -5}) && edge.tick(boundary, 0, 0, false).result == Result::Stepped && edge.completed(),
		"final goal boundary counts in order");
	edge.reset(); CHECK(boundary.removeSphere(id), "stale player setup");
	const auto oldTick = boundary.stepCount();
	CHECK(edge.tick(boundary, 0, 0, false).result == Result::Rejected && edge.progress() == 0 && boundary.stepCount() == oldTick,
		"stale player rejected unchanged");
	SimulationWorld wrong(1, 0.125f, {}); wrong.addSphere({{-3, 1, 1}, {}, 0.5f});
	CHECK(edge.tick(wrong, 0, 0, false).result == Result::Rejected && edge.progress() == 0 && wrong.stepCount() == 0, "wrong world rejected");
	SimulationWorld failing(1, 2.0f, {}); const BodyId extreme = failing.addSphere({{-3, 2, 1}, {0, std::numeric_limits<float>::max(), 0}, 0.5f});
	Course failure(failing, extreme);
	CHECK(failing.getSphere(extreme, before) && failure.tick(failing, 0, 0, false).result == Result::StepFailed &&
		failure.progress() == 0 && failing.stepCount() == 0 && failing.getSphere(extreme, after) && before.position == after.position && before.velocity == after.velocity,
		"failed step cannot advance progress");
	CHECK(failing.setSphereVelocity(extreme, {}) && failure.tick(failing, 0, 0, false).result == Result::Stepped && failure.progress() == 1,
		"explicit host recovery and retry");
	std::cout << "Ordered course checks passed.\n";
	return 0;
}
