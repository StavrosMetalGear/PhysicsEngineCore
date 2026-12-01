#include "examples/simulation_replay_playback.h"

#include <iostream>
#include <limits>
#include <utility>

using namespace simulation_replay;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool same(const Frame& a, const Frame& b)
{
	if (a.tick != b.tick || a.bodies.size() != b.bodies.size()) return false;
	for (std::size_t i = 0; i < a.bodies.size(); ++i) {
		const auto& x = a.bodies[i]; const auto& y = b.bodies[i];
		if (x.id != y.id || x.body.position != y.body.position || x.body.velocity != y.body.velocity ||
			x.body.radius != y.body.radius || x.body.mass != y.body.mass || x.body.isStatic != y.body.isStatic) return false;
	}
	return true;
}

int main()
{
	Log log; log.configuration = {2, 0.125f, {0.0f, -8.0f, 0.0f}, 4, 0.0f, 0.0f};
	Event player; player.action = Action::Add; player.id = 1; player.body = {{0.0f, 0.5f, 0.0f}, {}, 0.5f};
	Event wall; wall.action = Action::Add; wall.id = 2; wall.body = {{2.0f, 0.5f, 0.0f}, {}, 0.5f, true};
	Event move; move.action = Action::Velocity; move.id = 1; move.vector = {2.0f, 0.0f, 0.0f}; move.success = true;
	Event step; step.action = Action::Step; step.success = true;
	Event remove; remove.action = Action::Remove; remove.id = 2; remove.tick = 4; remove.success = true;
	Event stale = remove; stale.success = false;
	Event staleMove = move; staleMove.id = 2; staleMove.tick = 4; staleMove.success = false;
	Event restartMove = move; restartMove.tick = 4;
	log.events = {player, wall, move};
	for (int tick = 0; tick < 4; ++tick) { step.tick = tick; log.events.push_back(step); }
	log.events.insert(log.events.end(), {remove, stale, staleMove, restartMove});
	for (int tick = 4; tick < 8; ++tick) { step.tick = tick; log.events.push_back(step); }
	std::vector<Frame> frames; CHECK(replay(log, frames), "replay scripted movement");
	CHECK(frames[5].bodies[0].body.position[0] == 0.75f && frames[6].bodies[0].body.position[0] == 1.0f &&
		frames[6].bodies[0].body.velocity[0] == 0.0f, "touching obstacle stops player");
	CHECK(same(frames[7], frames[8]) && same(frames[8], frames[9]), "stale commands preserve world and tick");
	CHECK(frames.back().tick == 8 && frames.back().bodies[0].body.position[0] == 2.0f, "movement recovers after removal");
	Playback playback; CHECK(playback.load(log) && playback.setSpeed(2.0), "load playback");
	playback.setPaused(false); for (int i = 0; i < 9; ++i) playback.advance(0.25);
	CHECK(playback.position() == 9 && playback.paused() && playback.frame()->tick == 4 && !playback.event()->success,
		"stale failure pauses at unchanged tick");
	playback.setPaused(false); playback.advance(0.25);
	CHECK(playback.position() == 10 && playback.paused() && playback.event()->action == Action::Velocity, "next failure visible");
	playback.setPaused(false); playback.advance(0.25);
	CHECK(playback.position() == 11 && playback.event()->success, "recovery visible");
	auto invalid = log; std::swap(invalid.events[2], invalid.events[3]);
	std::vector<Frame> unchanged(1); unchanged[0].tick = 123;
	CHECK(!replay(invalid, unchanged) && unchanged.size() == 1 && unchanged[0].tick == 123,
		"misordered command rejected without output mutation");
	invalid = log; invalid.events[8].success = true;
	CHECK(!replay(invalid, unchanged) && unchanged[0].tick == 123, "false stale outcome rejected");
	SimulationWorld world(2, 0.125f, {0.0f, -8.0f, 0.0f}, 4);
	const BodyId p = world.addSphere(player.body), w = world.addSphere(wall.body);
	SphereBody before{}, after{};
	CHECK(p && w && world.getSphere(p, before) && !world.setSphereVelocity(w, {1.0f, 0.0f, 0.0f}) &&
		!world.setSphereVelocity(invalidBodyId, {1.0f, 0.0f, 0.0f}) && world.getSphere(p, after) &&
		before.position == after.position && before.velocity == after.velocity && world.stepCount() == 0,
		"static and invalid commands rejected unchanged");
	CHECK(!world.setSphereVelocity(p, {std::numeric_limits<float>::infinity(), 0.0f, 0.0f}) &&
		world.getSphere(p, after) && before.position == after.position && before.velocity == after.velocity && world.stepCount() == 0,
		"non-finite input rejected unchanged");
	Log failing; failing.configuration = {2, 2.0f, {}, 1, 0.0f, 0.0f};
	Event extreme = player; extreme.body.position[1] = 2.0f; extreme.body.velocity[0] = std::numeric_limits<float>::max();
	Event failedStep = step; failedStep.tick = 0; failedStep.success = false;
	Event stop = move; stop.vector = {}; stop.tick = 0;
	Event recoveredStep = step; recoveredStep.tick = 0;
	failing.events = {extreme, failedStep, stop, recoveredStep};
	std::vector<Frame> failureFrames;
	CHECK(replay(failing, failureFrames) && same(failureFrames[0], failureFrames[1]) &&
		failureFrames[2].tick == 0 && failureFrames[3].tick == 1, "failed world step rolls back and recovers after velocity command");
	CHECK(playback.load(failing) && playback.setSpeed(2.0), "load step failure fixture");
	playback.setPaused(false); playback.advance(0.25); playback.advance(0.25);
	CHECK(playback.position() == 2 && playback.paused() && !playback.event()->success && playback.frame()->tick == 0,
		"failed world step remains visible without advancing tick");
	std::cout << "Player movement replay checks passed.\n";
	return 0;
}
