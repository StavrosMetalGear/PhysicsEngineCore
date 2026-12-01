#include "examples/simulation_replay_playback.h"

#include <iostream>

using namespace simulation_replay;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	Log log; log.version = 2; log.configuration = {5, 0.25f, {}, 1, 0.0f, 0.0f};
	Event dynamic; dynamic.action = Action::Add; dynamic.id = 1; dynamic.body = {{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.25f};
	Event fixed; fixed.action = Action::Add; fixed.id = 2; fixed.body = {{-10.0f, 2.0f, 0.0f}, {}, 0.5f, true};
	Event fixed2 = fixed; fixed2.id = 3; fixed2.body.position[0] = -12.0f;
	Event pause; pause.action = Action::Guard; pause.chunkIds = {2, 3}; pause.vector = {-2.0f, 0.5f, 0.5f};
	Event failed; failed.action = Action::Add; failed.body = fixed.body; failed.body.radius = -1.0f;
	Event recovery = pause; recovery.vector[1] = 4.0f; recovery.guardOutcome = GuardOutcome::Stepped;
	log.events = {dynamic, fixed, fixed2, pause, failed, recovery};
	std::string bytes; Log copy; std::vector<Frame> frames;
	CHECK(write(log, bytes) && read(bytes, copy) && copy.version == 2 && replay(copy, frames), "version 2 round trip");
	CHECK(frames[3].tick == 0 && frames[4].tick == 0 && frames[5].tick == 1, "pause and failure preserve event order");
	Playback playback; CHECK(playback.load(copy) && playback.setSpeed(2.0), "load playback");
	playback.setPaused(false); for (int i = 0; i < 4; ++i) playback.advance(0.25);
	CHECK(playback.position() == 4 && playback.paused() && playback.event()->guardOutcome == GuardOutcome::Paused,
		"guard pause visible in playback");
	playback.setPaused(false); playback.advance(0.25);
	CHECK(playback.position() == 5 && playback.paused(), "failed add visible");
	playback.setPaused(false); playback.advance(0.25);
	CHECK(playback.position() == 6 && playback.paused() && playback.frame()->tick == 1, "recovery visible");
	auto bad = log; bad.events[3].guardOutcome = GuardOutcome::Stepped;
	std::vector<Frame> sentinel(1); sentinel[0].tick = 123;
	CHECK(!replay(bad, sentinel) && sentinel.size() == 1 && sentinel[0].tick == 123, "changed outcome rejected without output mutation");
	bad = log; bad.events[3].vector[1] = 4.0f;
	CHECK(!replay(bad, sentinel), "changed policy input changing result rejected");
	bad = log; bad.events[3].chunkIds[0] = 1; bad.events[3].guardOutcome = GuardOutcome::Stepped;
	CHECK(!replay(bad, sentinel), "invalid active chunk rejected");
	bad = log; bad.events[5].tick = 1; CHECK(!replay(bad, sentinel), "event tick mismatch rejected");
	bad = log; bad.version = 1; std::string untouched = "sentinel";
	CHECK(!write(bad, untouched) && untouched == "sentinel", "version 1 rejects guard event");
	Log out; out.configuration.capacity = 123;
	const auto pos = bytes.find("GUARD 0 2 3"); CHECK(pos != std::string::npos, "guard token found");
	auto corrupt = bytes; corrupt.replace(pos, 5, "GUARX");
	CHECK(!read(corrupt, out) && out.configuration.capacity == 123, "malformed input preserves output");
	corrupt = bytes.substr(0, pos + 15);
	CHECK(!read(corrupt, out) && out.configuration.capacity == 123, "truncated input preserves output");
	corrupt = bytes; corrupt.replace(corrupt.find("PEC_REPLAY 2"), 12, "PEC_REPLAY 1");
	CHECK(!read(corrupt, out), "version 1 guard syntax rejected");
	std::cout << "Guard replay format checks passed.\n";
	return 0;
}
