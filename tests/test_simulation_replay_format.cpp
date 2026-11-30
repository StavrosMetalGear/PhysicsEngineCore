#include "examples/simulation_replay.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace simulation_replay;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static Event add(std::uint64_t tick, BodyId id, SphereBody body)
{
	Event e; e.action = Action::Add; e.tick = tick; e.id = id; e.body = body; return e;
}
static Event action(Action type, std::uint64_t tick, BodyId id, bool expected)
{
	Event e; e.action = type; e.tick = tick; e.id = id; e.success = expected; return e;
}
static bool equalFrames(const std::vector<Frame>& a, const std::vector<Frame>& b)
{
	if (a.size() != b.size()) return false;
	for (std::size_t i = 0; i < a.size(); ++i) {
		if (a[i].tick != b[i].tick || a[i].bodies.size() != b[i].bodies.size()) return false;
		for (std::size_t j = 0; j < a[i].bodies.size(); ++j) {
			const auto& x = a[i].bodies[j]; const auto& y = b[i].bodies[j];
			if (x.id != y.id || x.body.position != y.body.position || x.body.velocity != y.body.velocity ||
				x.body.radius != y.body.radius || x.body.isStatic != y.body.isStatic || x.body.mass != y.body.mass) return false;
		}
	}
	return true;
}

int main()
{
	Log log;
	log.configuration = {5, 2.0f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f};
	const SphereBody player{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody a{{2.0f, 2.0f, 4.0f}, {}, 0.5f, true};
	const SphereBody b{{2.0f, 2.0f, -4.0f}, {}, 0.5f, true};
	SphereBody bad = b; bad.radius = -1.0f;
	const SphereBody extreme{{20.0f, 2.0f, 0.0f}, {std::numeric_limits<float>::max(), 0.0f, 0.0f}, 0.5f};
	log.events = {add(0, 1, player), add(0, 2, a), add(0, 3, b),
		add(0, 4, a), add(0, 0, bad), action(Action::Remove, 0, 4, true),
		add(0, 5, a), add(0, 6, b), action(Action::Remove, 0, 2, true),
		action(Action::Remove, 0, 3, true), action(Action::Remove, 0, 4, false),
		add(0, 7, extreme), action(Action::Step, 0, 0, false),
		action(Action::Remove, 0, 7, true), action(Action::Step, 0, 0, true)};
	std::vector<Frame> original, decodedFrames;
	CHECK(replay(log, original), "execute recorded event sequence");
	std::string bytes = "unchanged";
	CHECK(write(log, bytes), "write valid log");
	Log decoded;
	CHECK(read(bytes, decoded) && replay(decoded, decodedFrames) && equalFrames(original, decodedFrames), "round trip and frames");
	CHECK(original[5].bodies.size() == 3 && original[6].bodies.back().id == 5 && original[12].tick == 0 &&
		original.back().tick == 1, "rollback consumes id and failed step preserves tick");
	Log sentinel; sentinel.configuration.capacity = 123;
	for (std::size_t n = 0; n < bytes.size(); ++n) {
		if (n > 0 && bytes[n - 1] == '\n' && n == bytes.size() - 1) continue;
		Log out = sentinel;
		if (read(bytes.substr(0, n), out)) {
			CHECK(n == bytes.size() - 1, "only final newline may be omitted");
		} else CHECK(out.configuration.capacity == 123, "truncation preserves output");
	}
	auto reject = [&](std::string text) { Log out = sentinel; return !read(text, out) && out.configuration.capacity == 123; };
	std::string corrupt = bytes; corrupt.replace(corrupt.find("PEC_REPLAY 1"), 12, "PEC_REPLAY 2");
	CHECK(reject(corrupt), "unsupported version");
	CHECK(reject(bytes + "unexpected"), "trailing garbage");
	corrupt = bytes; const auto pos = corrupt.find("40000000"); CHECK(pos != std::string::npos, "float token found");
	corrupt.replace(pos, 8, "7f800000"); CHECK(reject(corrupt), "non-finite float rejected");
	corrupt = bytes; const auto step = corrupt.find("STEP 0 0"); CHECK(step != std::string::npos, "step found");
	corrupt.replace(step, 8, "STEP 1 0"); CHECK(reject(corrupt), "tick ordering rejected");
	corrupt = bytes; const auto id = corrupt.find("ADD 0 5 "); CHECK(id != std::string::npos, "id found");
	corrupt.replace(id, 8, "ADD 0 4 "); CHECK(reject(corrupt), "identifier mismatch rejected");
	corrupt = bytes; corrupt[0] = 'X'; CHECK(reject(corrupt), "bad magic rejected");
	CHECK(reject(std::string(maxBytes + 1, ' ')), "oversized input rejected");
	corrupt = bytes; const auto remove = corrupt.find("REMOVE 0 4 1");
	CHECK(remove != std::string::npos, "remove event found");
	corrupt.replace(remove, 12, "REMOVE 0 4 2"); CHECK(reject(corrupt), "invalid boolean rejected");
	corrupt = bytes; corrupt.replace(remove, 12, "REMOVE 0 4 01");
	CHECK(reject(corrupt), "noncanonical boolean rejected");
	corrupt = bytes; const auto events = corrupt.find("EVENTS 15");
	CHECK(events != std::string::npos, "event count found");
	corrupt.replace(events, 9, "EVENTS 10001"); CHECK(reject(corrupt), "excessive event count rejected");
	corrupt = bytes; const auto config = corrupt.find("CONFIG 5 ");
	CHECK(config != std::string::npos, "config found");
	corrupt.replace(config, 9, "CONFIG 4097 "); CHECK(reject(corrupt), "excessive capacity rejected");
	corrupt = bytes; const auto name = corrupt.find("STEP 0 0");
	corrupt.replace(name, 4, "WAIT"); CHECK(reject(corrupt), "unknown event rejected");
	Log zeros; zeros.configuration = log.configuration;
	SphereBody zeroBody = player; zeroBody.velocity[2] = -0.0f;
	zeros.events.push_back(add(0, 1, zeroBody));
	std::string zeroText; Log zeroCopy;
	CHECK(write(zeros, zeroText) && read(zeroText, zeroCopy) &&
		std::signbit(zeroCopy.events[0].body.velocity[2]), "signed zero survives encoding");
	auto invalid = log; invalid.events[0].body.radius = std::numeric_limits<float>::quiet_NaN();
	std::string unchanged = "sentinel";
	CHECK(!write(invalid, unchanged) && unchanged == "sentinel", "invalid writer input preserves output");
	invalid = log; invalid.events[12].success = true;
	std::vector<Frame> untouched(1); untouched[0].tick = 123;
	CHECK(!replay(invalid, untouched) && untouched.size() == 1 && untouched[0].tick == 123,
		"semantic failure preserves replay output");
	std::cout << "Replay format checks passed.\n";
	return 0;
}
