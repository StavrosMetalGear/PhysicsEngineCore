#include "examples/simulation_replay_playback.h"
#include "examples/simulation_replay_inspection.h"

#include <iostream>
#include <limits>
#include <utility>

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
	GuardDetails details;
	CHECK(inspectGuard(playback.event(), details) && details.outcome == "GUARD PAUSED" &&
		details.chunkIds == "Chunk IDs: 2, 3" && details.interval == "Host-declared X interval: [-2, 0.5]" &&
		details.displacement == "Max displacement: 0.5", "guard details reflect current event");
	Event noGuard; noGuard.action = Action::Step;
	CHECK(!inspectGuard(&noGuard, details) && details.outcome == "GUARD PAUSED" && !inspectGuard(nullptr, details),
		"non-guard inspection preserves output");
	Event stepFailure = pause; stepFailure.guardOutcome = GuardOutcome::StepFailed;
	CHECK(inspectGuard(&stepFailure, details) && details.outcome == "GUARD STEP FAILED", "step failure distinguished");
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
	bad = log; bad.events[3].chunkIds = {2, 2}; bad.events[3].guardOutcome = GuardOutcome::Stepped;
	CHECK(!replay(bad, sentinel), "duplicate chunk ids reject expected step");
	bad = log; bad.events[3].chunkIds = {2, 999}; bad.events[3].guardOutcome = GuardOutcome::Stepped;
	CHECK(!replay(bad, sentinel), "stale chunk id rejects expected step");
	bad = log; bad.events[3].guardOutcome = static_cast<GuardOutcome>(3);
	CHECK(!write(bad, untouched) && untouched == "sentinel", "invalid outcome enum rejected");
	bad = log; bad.events[3].vector[0] = std::numeric_limits<float>::infinity();
	CHECK(!replay(bad, sentinel), "non-finite policy input rejected");
	corrupt = bytes; const auto newline = corrupt.find('\n', pos); CHECK(newline != std::string::npos, "guard line end");
	corrupt.replace(newline - 1, 1, "3");
	CHECK(!read(corrupt, out) && out.configuration.capacity == 123, "invalid encoded outcome rejected");
	corrupt = bytes; const auto floatPos = corrupt.find("c0000000", pos); CHECK(floatPos != std::string::npos, "policy float located");
	corrupt.replace(floatPos, 8, "7f800000"); CHECK(!read(corrupt, out), "non-finite encoded input rejected");
	Log invalidMapping = log; invalidMapping.events.resize(4);
	invalidMapping.events[3].chunkIds = {2, 2};
	CHECK(replay(invalidMapping, sentinel) && sentinel.back().tick == 0,
		"invalid chunk mapping can validly record a guard pause");
	bad = log; bad.events[3].guardOutcome = GuardOutcome::StepFailed;
	CHECK(!replay(bad, sentinel), "step-failure outcome cannot be substituted for a guard pause");
	bad = log; bad.events[5].guardOutcome = GuardOutcome::StepFailed;
	const auto oldSize = sentinel.size(); const auto oldTick = sentinel.back().tick;
	CHECK(!replay(bad, sentinel) && sentinel.size() == oldSize && sentinel.back().tick == oldTick,
		"step-failure outcome cannot be substituted for a successful guard step");
	std::string invalidBytes = bytes; const auto guardLine = invalidBytes.find("GUARD 0 2 3");
	CHECK(guardLine != std::string::npos, "locate guard decision");
	const auto guardEnd = invalidBytes.find('\n', guardLine);
	CHECK(guardEnd != std::string::npos, "locate guard outcome");
	invalidBytes[guardEnd - 1] = '2';
	CHECK(!read(invalidBytes, out) && out.configuration.capacity == 123,
		"falsely encoded step failure rejected without replacing output");
	bad = log; std::swap(bad.events[3], bad.events[5]);
	CHECK(!replay(bad, sentinel) && sentinel.size() == oldSize && sentinel.back().tick == oldTick,
		"reordered same-tick guard decisions rejected");
	bad = log; bad.events[3].chunkIds = {2, 999};
	CHECK(replay(bad, frames) && frames[3].tick == 0, "stale mapping can be recorded as a pause");
	Event badInspection = pause; badInspection.guardOutcome = static_cast<GuardOutcome>(42);
	details.outcome = "unchanged";
	CHECK(!inspectGuard(&badInspection, details) && details.outcome == "unchanged", "invalid inspection preserves output");
	std::cout << "Guard replay format checks passed.\n";
	return 0;
}
