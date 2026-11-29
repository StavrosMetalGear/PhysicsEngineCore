#include "experimental/SimulationWorld.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

enum class Action { Add, Step, Position, Velocity, Impulse, Remove };

struct Command {
	std::uint64_t tick;
	Action action;
	BodyId id;
	SphereBody body;
	std::array<float, 3> vector;
	bool expectedSuccess;
};

struct Frame {
	std::uint64_t tick;
	std::size_t count;
	std::array<SphereSnapshot, 3> bodies;
};

bool sameFrame(const Frame& a, const Frame& b)
{
	if (a.tick != b.tick || a.count != b.count) return false;
	for (std::size_t i = 0; i < a.count; ++i) {
		const SphereSnapshot& first = a.bodies[i];
		const SphereSnapshot& second = b.bodies[i];
		if (first.id != second.id || first.body.position != second.body.position ||
			first.body.velocity != second.body.velocity || first.body.radius != second.body.radius ||
			first.body.isStatic != second.body.isStatic || first.body.mass != second.body.mass) return false;
	}
	return true;
}

template <std::size_t N>
bool runLog(const std::array<Command, N>& commands, std::array<Frame, N>& frames)
{
	SimulationWorld world(3, 2.0f, {0.0f, 0.0f, 0.0f});
	for (std::size_t i = 0; i < N; ++i) {
		const Command& command = commands[i];
		if (world.stepCount() != command.tick) return false;
		bool success = false;
		switch (command.action) {
		case Action::Add: {
			const BodyId added = world.addSphere(command.body);
			success = added != invalidBodyId;
			if (success && added != command.id) return false;
			break;
		}
		case Action::Step: success = world.step(); break;
		case Action::Position: success = world.setSpherePosition(command.id, command.vector); break;
		case Action::Velocity: success = world.setSphereVelocity(command.id, command.vector); break;
		case Action::Impulse: success = world.applySphereImpulse(command.id, command.vector); break;
		case Action::Remove: success = world.removeSphere(command.id); break;
		}
		if (success != command.expectedSuccess) return false;
		Frame& frame = frames[i];
		frame.tick = world.stepCount();
		if (!world.copySpheres(frame.bodies.data(), frame.bodies.size(), frame.count) ||
			frame.count > frame.bodies.size()) return false;
	}
	return true;
}

}

int main()
{
	const SphereBody player{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody obstacle{{12.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
	const SphereBody extreme{{20.0f, 2.0f, 0.0f}, {std::numeric_limits<float>::max(), 0.0f, 0.0f}, 0.5f};
	const SphereBody replacement{{30.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody unused{};
	const std::array<Command, 14> log{{
		{0, Action::Add, 1, player, {}, true},
		{0, Action::Add, 2, obstacle, {}, true},
		{0, Action::Step, 0, unused, {}, true},
		{1, Action::Add, 3, extreme, {}, true},
		{1, Action::Step, 0, unused, {}, false},
		{1, Action::Position, 3, unused, {-20.0f, 2.0f, 0.0f}, true},
		{1, Action::Step, 0, unused, {}, false},
		{1, Action::Velocity, 3, unused, {0.0f, 0.0f, 0.0f}, true},
		{1, Action::Step, 0, unused, {}, true},
		{2, Action::Remove, 3, unused, {}, true},
		{2, Action::Add, 4, replacement, {}, true},
		{2, Action::Impulse, 3, unused, {1.0f, 0.0f, 0.0f}, false},
		{2, Action::Impulse, 1, unused, {1.0f, 0.0f, 0.0f}, true},
		{2, Action::Step, 0, unused, {}, true}
	}};
	std::array<Frame, log.size()> recorded{};
	std::array<Frame, log.size()> replayed{};
	CHECK(runLog(log, recorded), "execute recovery command log");
	CHECK(recorded[2].tick == 1 && recorded[2].bodies[0].body.position[0] == 2.0f,
		"first successful step checkpoint");
	CHECK(sameFrame(recorded[3], recorded[4]) && sameFrame(recorded[5], recorded[6]),
		"failed steps preserve tick and all body states");
	CHECK(recorded[5].bodies[2].body.position[0] == -20.0f && recorded[8].tick == 2 &&
		recorded[8].bodies[0].body.position[0] == 4.0f, "teleport and recovery checkpoints");
	CHECK(recorded[10].count == 3 && recorded[10].bodies[2].id == 4 &&
		sameFrame(recorded[10], recorded[11]), "replacement uses new id and stale command changes nothing");
	CHECK(recorded[13].tick == 3 && recorded[13].bodies[0].body.position[0] == 8.0f &&
		recorded[13].bodies[0].body.velocity[0] == 2.0f, "recovered simulation checkpoint");
	CHECK(runLog(log, replayed), "replay recovery command log");
	for (std::size_t i = 0; i < log.size(); ++i) {
		CHECK(sameFrame(recorded[i], replayed[i]), "replay matches after each command and step");
	}
	auto altered = log;
	altered[11].expectedSuccess = true;
	CHECK(!runLog(altered, replayed), "unexpected stale command success detected");
	altered = log;
	altered[7].tick = 2;
	CHECK(!runLog(altered, replayed), "incorrect tick boundary detected");
	altered = log;
	altered[10].id = 3;
	CHECK(!runLog(altered, replayed), "incorrect replacement id detected");
	altered = log;
	altered[12].vector[0] = 0.5f;
	CHECK(runLog(altered, replayed) && !sameFrame(recorded[12], replayed[12]),
		"changed successful command causes detectable divergence");
	std::cout << "Simulation replay recovery checks passed.\n";
	return 0;
}
