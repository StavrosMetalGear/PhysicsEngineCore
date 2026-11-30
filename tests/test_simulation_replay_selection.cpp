#include "examples/simulation_replay_playback.h"
#include "examples/simulation_replay_selection.h"

#include <iostream>

using namespace simulation_replay;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	Log log; log.configuration = {3, 0.25f, {}, 1, 0.0f, 0.0f};
	Event first; first.action = Action::Add; first.id = 1;
	first.body = {{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	Event second = first; second.id = 2; second.body.position[2] = 4.0f;
	Event fail; fail.action = Action::Remove; fail.id = 99;
	Event step; step.action = Action::Step; step.success = true;
	Event remove; remove.action = Action::Remove; remove.id = 1; remove.tick = 1; remove.success = true;
	Event replacement = first; replacement.id = 3; replacement.tick = 1;
	log.events = {first, second, fail, step, remove, replacement};
	Playback playback; ReplaySelection selection;
	CHECK(playback.load(log) && !selection.next(playback.frame()), "empty initial selection");
	CHECK(playback.step() && selection.next(playback.frame()) && selection.id() == 1, "select first body");
	CHECK(playback.step(), "add second body"); selection.reconcile(playback.frame());
	CHECK(selection.id() == 1 && selection.next(playback.frame()) && selection.id() == 2, "preserve ID and select next");
	CHECK(selection.next(playback.frame()) && selection.id() == 1 && selection.next(playback.frame(), true) && selection.id() == 2,
		"cycle forward and backward");
	CHECK(playback.step() && !playback.event()->success && playback.frame()->tick == 0, "failed event at same tick");
	selection.reconcile(playback.frame()); CHECK(selection.id() == 2, "failure preserves selection");
	CHECK(selection.next(playback.frame()) && playback.step(), "select moving body and step");
	selection.reconcile(playback.frame());
	CHECK(selection.selected(playback.frame()) && selection.selected(playback.frame())->body.position[0] == 0.25f,
		"selection shows current snapshot after movement");
	CHECK(playback.step(), "remove selected body"); selection.reconcile(playback.frame());
	CHECK(!selection.selected(playback.frame()) && selection.id() == invalidBodyId, "removed body clears selection");
	CHECK(playback.step(), "add replacement"); selection.reconcile(playback.frame());
	CHECK(!selection.selected(playback.frame()) && selection.next(playback.frame()) && selection.id() == 2 &&
		selection.next(playback.frame()) && selection.id() == 3, "replacement is not silently selected");
	CHECK(!playback.step(), "end of log"); selection.reconcile(playback.frame());
	CHECK(selection.id() == 3, "selection remains at end");
	playback.restart(); selection.reconcile(playback.frame());
	CHECK(selection.id() == invalidBodyId && !selection.selected(playback.frame()), "restart clears selection");
	CHECK(playback.step() && selection.next(playback.frame(), true) && selection.id() == 1, "reverse selects last if none selected");
	std::cout << "Replay selection checks passed.\n";
	return 0;
}
