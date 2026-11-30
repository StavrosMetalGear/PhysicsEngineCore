#include "examples/simulation_replay_playback.h"

#include <iostream>
#include <limits>

using namespace simulation_replay;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	Log log; log.configuration = {2, 0.25f, {}, 1, 0.0f, 0.0f};
	Event add; add.action = Action::Add; add.id = 1; add.body = {{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	Event failed; failed.action = Action::Remove; failed.id = 99; failed.success = false;
	Event step; step.action = Action::Step; step.success = true;
	log.events = {add, failed, step};
	Playback playback;
	CHECK(playback.load(log) && playback.paused() && playback.position() == 0 && !playback.frame(), "initial state");
	playback.advance(1.0);
	CHECK(playback.position() == 0, "paused playback does not advance");
	CHECK(playback.step() && playback.event()->action == Action::Add && playback.frame()->tick == 0, "first event");
	CHECK(playback.step() && playback.event()->action == Action::Remove && !playback.event()->success &&
		playback.frame()->tick == 0, "failed event visible at unchanged tick");
	CHECK(playback.step() && playback.frame()->tick == 1 && !playback.step(), "last event and end");
	playback.setPaused(false);
	CHECK(playback.paused(), "cannot play beyond end");
	playback.restart();
	CHECK(playback.paused() && playback.position() == 0 && !playback.event(), "restart");
	CHECK(!playback.setSpeed(0.0) && !playback.setSpeed(std::numeric_limits<double>::quiet_NaN()) &&
		playback.setSpeed(2.0), "speed validation");
	playback.setPaused(false);
	playback.advance(0.25);
	CHECK(playback.position() == 1 && !playback.paused(), "speed advances one event");
	playback.advance(0.25);
	CHECK(playback.position() == 2 && playback.event()->action == Action::Remove && playback.paused(), "automatic failure pauses visibly");
	playback.setPaused(true); playback.advance(1.0);
	CHECK(playback.position() == 2, "pause holds position");
	playback.setPaused(false); playback.advance(0.25);
	CHECK(playback.position() == 3 && playback.paused(), "end automatically pauses");
	Log invalid = log; invalid.events[0].id = 2;
	CHECK(!playback.load(invalid) && playback.position() == 3 && playback.count() == 3, "invalid load preserves state");
	Log empty; empty.configuration = log.configuration;
	CHECK(playback.load(empty) && !playback.step(), "empty replay");
	playback.setPaused(false);
	CHECK(playback.paused() && playback.position() == 0, "empty replay cannot play");
	Event badAdd = add; badAdd.id = invalidBodyId; badAdd.body.radius = -1.0f;
	Event extreme = add; extreme.body.velocity[0] = std::numeric_limits<float>::max();
	Event failedStep = step; failedStep.success = false;
	Log failures; failures.configuration = {2, 2.0f, {}, 1, 0.0f, 0.0f};
	failures.events = {badAdd, extreme, failedStep};
	CHECK(playback.load(failures), "load failed add and step");
	playback.setSpeed(8.0); playback.setPaused(false); playback.advance(1.0);
	CHECK(playback.position() == 1 && playback.paused() && playback.frame()->tick == 0, "failed add pauses at tick zero");
	playback.setPaused(false); playback.advance(1.0);
	CHECK(playback.position() == 2, "large elapsed time does not skip events");
	playback.advance(1.0);
	CHECK(playback.position() == 3 && playback.paused() && !playback.event()->success && playback.frame()->tick == 0,
		"failed step remains visible without advancing tick");
	CHECK(playback.load(log) && playback.setSpeed(1.0), "reset timing fixture");
	playback.setPaused(false); playback.advance(0.2); playback.advance(-1.0);
	playback.advance(std::numeric_limits<double>::infinity()); playback.advance(0.29);
	CHECK(playback.position() == 0, "invalid times ignored and fractional time retained");
	playback.advance(0.02);
	CHECK(playback.position() == 1 && playback.frame()->tick == 0, "fractional intervals advance in order");
	playback.advance(1000.0);
	CHECK(playback.position() == 2 && playback.paused() && !playback.event()->success, "long delay preserves failed same-tick event");
	playback.advance(1000.0);
	CHECK(playback.position() == 2, "failed event remains visible while paused");
	playback.setPaused(false); CHECK(playback.step() && playback.paused() && playback.position() == 3,
		"manual step pauses even when previously playing");
	playback.restart(); playback.setPaused(false); playback.advance(0.3); playback.setPaused(true);
	playback.setPaused(false); playback.advance(0.3);
	CHECK(playback.position() == 0, "pause discards partial elapsed time");
	playback.advance(0.2); CHECK(playback.position() == 1, "resume starts new timing interval");
	playback.restart(); playback.setPaused(false); playback.advance(0.4); playback.advance(0.2);
	CHECK(playback.position() == 1, "fractional overshoot advances first event");
	playback.advance(0.39); CHECK(playback.position() == 1, "fractional overshoot retained without early event");
	playback.advance(0.02); CHECK(playback.position() == 2 && playback.paused(), "retained time reaches next event");
	std::cout << "Replay playback checks passed.\n";
	return 0;
}
