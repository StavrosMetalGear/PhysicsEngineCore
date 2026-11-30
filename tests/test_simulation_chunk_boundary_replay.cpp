#include "examples/simulation_chunk_boundary.h"

#include <array>
#include <iostream>

using namespace simulation_chunk_boundary;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

enum class Action { Step, Transition, RemoveBlocker, Resume };
struct Command { std::uint64_t tick; Action action; bool expected; };
struct Frame {
	std::uint64_t tick;
	std::size_t count;
	std::array<SphereSnapshot, 5> bodies;
	std::array<BodyId, 2> first;
	std::array<BodyId, 2> second;
};

bool sameFrame(const Frame& a, const Frame& b)
{
	if (a.tick != b.tick || a.count != b.count || a.first != b.first || a.second != b.second) return false;
	for (std::size_t i = 0; i < a.count; ++i) {
		const auto& x = a.bodies[i];
		const auto& y = b.bodies[i];
		if (x.id != y.id || x.body.position != y.body.position || x.body.velocity != y.body.velocity ||
			x.body.radius != y.body.radius || x.body.isStatic != y.body.isStatic || x.body.mass != y.body.mass) return false;
	}
	return true;
}

template <std::size_t N>
bool run(const std::array<Command, N>& log, std::array<Frame, N>& frames)
{
	Scenario scene;
	if (!scene.initialize()) return false;
	bool paused = false;
	for (std::size_t i = 0; i < N; ++i) {
		const Command& command = log[i];
		if (scene.world.stepCount() != command.tick) return false;
		bool success = false;
		switch (command.action) {
		case Action::Step:
			if (paused) return false;
			success = scene.world.step();
			break;
		case Action::Transition:
			success = scene.tryTransition();
			paused = !success;
			break;
		case Action::RemoveBlocker: success = scene.world.removeSphere(scene.blocker); break;
		case Action::Resume:
			if (paused || !active(scene.world, scene.second)) return false;
			success = scene.world.setSphereVelocity(scene.player, {1.0f, 0.0f, 0.0f});
			break;
		}
		if (success != command.expected) return false;
		Frame& frame = frames[i];
		frame.tick = scene.world.stepCount();
		frame.first = scene.first.ids;
		frame.second = scene.second.ids;
		if (!scene.world.copySpheres(frame.bodies.data(), frame.bodies.size(), frame.count) || frame.count > frame.bodies.size()) return false;
	}
	return true;
}

}

int main()
{
	std::array<Command, 21> log{};
	log[0] = {0, Action::Step, true};
	log[1] = {1, Action::Transition, false};
	log[2] = {1, Action::RemoveBlocker, true};
	log[3] = {1, Action::Transition, true};
	log[4] = {1, Action::Resume, true};
	for (std::size_t i = 5; i < log.size(); ++i) log[i] = {i - 4, Action::Step, true};
	std::array<Frame, log.size()> first{}, replay{};
	CHECK(run(log, first) && run(log, replay), "run and replay boundary scenario");
	for (std::size_t i = 0; i < log.size(); ++i) CHECK(sameFrame(first[i], replay[i]), "matching event frame");
	CHECK(sameFrame(first[0], first[1]) && first[0].bodies[0].body.position[0] == 0.0f &&
		first[3].second == (std::array<BodyId, 2>{5, 6}) && first.back().tick == 17 &&
		first.back().bodies[0].body.position[0] == 3.0f && first.back().bodies[0].body.velocity[0] == 0.0f,
		"failed load pauses, recovery loads and player contacts obstacle");
	auto invalid = log;
	invalid[2] = {1, Action::Step, true};
	CHECK(!run(invalid, replay), "paused host refuses to step into missing geometry");
	invalid = log;
	invalid[3].tick = 2;
	CHECK(!run(invalid, replay), "wrong transition tick detected");
	std::cout << "Simulation chunk boundary replay checks passed.\n";
	return 0;
}
