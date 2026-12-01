#include "examples/simulation_replay_file.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>

using namespace simulation_replay;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool put(const std::filesystem::path& path, const std::string& bytes)
{
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
	out.close();
	return !out.fail();
}

int main()
{
	const auto root = std::filesystem::temp_directory_path();
	std::filesystem::path directory;
	for (unsigned int i = 0; i < 1000; ++i) {
		auto candidate = root / ("physics-replay-test-" + std::to_string(i));
		std::error_code ec;
		if (std::filesystem::create_directory(candidate, ec)) { directory = candidate; break; }
	}
	CHECK(!directory.empty(), "create private test directory");
	struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(path, ec); } } cleanup{directory};
	const auto path = directory / "replay.txt";
	Log log; log.configuration = {3, 2.0f, {}, 1, 0.0f, 0.0f};
	const SphereBody player{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody fixed{{20.0f, 2.0f, 0.0f}, {}, 0.5f, true};
	SphereBody bad = fixed; bad.radius = -1.0f;
	auto add = [&](BodyId id, const SphereBody& body) { Event e; e.action = Action::Add; e.id = id; e.body = body; log.events.push_back(e); };
	auto remove = [&](BodyId id, bool success) { Event e; e.action = Action::Remove; e.id = id; e.success = success; log.events.push_back(e); };
	add(1, player); add(2, fixed); add(0, bad); remove(2, true); remove(2, false); add(3, fixed);
	Event step; step.action = Action::Step; step.success = true; log.events.push_back(step);
	std::string bytes, error;
	CHECK(write(log, bytes) && writeNewFile(path, log, error) && error.empty(), "exclusive create");
	CHECK(!writeNewFile(path, log, error) && !error.empty(), "existing file not overwritten");
	Log loaded;
	std::vector<Frame> expected, actual;
	CHECK(readFile(path, loaded, error) && replay(log, expected) && replay(loaded, actual) &&
		expected.size() == actual.size() && actual[5].bodies.back().id == 3 && actual.back().tick == 1,
		"file round trip replays failure, stale id and id history");
	for (std::size_t i = 0; i < expected.size(); ++i) {
		CHECK(expected[i].tick == actual[i].tick && expected[i].bodies.size() == actual[i].bodies.size(), "frame metadata");
		for (std::size_t j = 0; j < expected[i].bodies.size(); ++j) {
			const auto& a = expected[i].bodies[j]; const auto& b = actual[i].bodies[j];
			CHECK(a.id == b.id && a.body.position == b.body.position && a.body.velocity == b.body.velocity &&
				a.body.radius == b.body.radius && a.body.mass == b.body.mass && a.body.isStatic == b.body.isStatic, "frame contents");
		}
	}
	SimulationWorld live(1, 0.25f, {});
	const BodyId liveId = live.addSphere(player);
	Log sentinel; sentinel.configuration.capacity = 99;
	auto rejected = [&](const std::string& text) {
		if (!put(path, text)) return false;
		Log output = sentinel;
		return !readFile(path, output, error) && output.configuration.capacity == 99;
	};
	CHECK(rejected(bytes.substr(0, bytes.size() / 2)), "truncated file rejected");
	std::string corrupt = bytes; corrupt[0] = 'X'; CHECK(rejected(corrupt), "corrupt file rejected");
	corrupt = bytes; corrupt.replace(corrupt.find("PEC_REPLAY 1"), 12, "PEC_REPLAY 3");
	CHECK(rejected(corrupt), "unknown version rejected");
	corrupt = bytes; const auto tick = corrupt.find("STEP 0 1"); CHECK(tick != std::string::npos, "step located");
	corrupt.replace(tick, 8, "STEP 1 1"); CHECK(rejected(corrupt), "wrong ordering rejected");
	CHECK(rejected(std::string(maxBytes + 1, ' ')), "oversized file rejected");
	Log unchanged = sentinel;
	CHECK(!readFile(directory / "missing", unchanged, error) && unchanged.configuration.capacity == 99,
		"missing file preserves output");
	SphereBody observed{};
	CHECK(liveId && live.stepCount() == 0 && live.bodyCount() == 1 && live.getSphere(liveId, observed) &&
		observed.position == player.position && observed.velocity == player.velocity, "rejected files do not touch live world");
	std::cout << "Replay file checks passed.\n";
	return 0;
}
