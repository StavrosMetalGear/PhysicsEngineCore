#include "experimental/SimulationWorld.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

enum class CommandType { Add, Impulse, Remove };

struct Command {
	std::uint64_t tick;
	CommandType type;
	BodyId id;
	SphereBody body;
	std::array<float, 3> impulse;
	bool expectedSuccess;
};

struct Frame {
	std::uint64_t tick;
	std::size_t count;
	std::array<SphereSnapshot, 2> bodies;
};

constexpr SphereBody player{{0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
constexpr SphereBody obstacle{{2.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
constexpr SphereBody unused{};

bool runLog(const std::array<Command, 5>& commands, std::array<Frame, 5>& frames)
{
	SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f});
	std::size_t commandIndex = 0;
	for (Frame& frame : frames) {
		const std::uint64_t tick = world.stepCount();
		if (commandIndex < commands.size() && commands[commandIndex].tick < tick) return false;
		while (commandIndex < commands.size() && commands[commandIndex].tick == tick) {
			const Command& command = commands[commandIndex++];
			bool success = false;
			switch (command.type) {
			case CommandType::Add: {
				const BodyId added = world.addSphere(command.body);
				success = added != invalidBodyId;
				if (success && added != command.id) return false;
				break;
			}
			case CommandType::Impulse:
				success = world.applySphereImpulse(command.id, command.impulse);
				break;
			case CommandType::Remove:
				success = world.removeSphere(command.id);
				break;
			}
			if (success != command.expectedSuccess) return false;
		}
		if (!world.step()) return false;
		frame.tick = world.stepCount();
		if (!world.copySpheres(frame.bodies.data(), frame.bodies.size(), frame.count) ||
			frame.count > frame.bodies.size()) return false;
	}
	return commandIndex == commands.size();
}

bool sameFrame(const Frame& first, const Frame& second)
{
	if (first.tick != second.tick || first.count != second.count) return false;
	for (std::size_t index = 0; index < first.count; ++index) {
		const SphereSnapshot& a = first.bodies[index];
		const SphereSnapshot& b = second.bodies[index];
		if (a.id != b.id || a.body.position != b.body.position || a.body.velocity != b.body.velocity ||
			a.body.radius != b.body.radius || a.body.isStatic != b.body.isStatic || a.body.mass != b.body.mass) return false;
	}
	return true;
}

}

int main()
{
	const std::array<Command, 5> log{{
		{0, CommandType::Add, 1, player, {}, true},
		{0, CommandType::Add, 2, obstacle, {}, true},
		{0, CommandType::Impulse, 1, unused, {4.0f, 0.0f, 0.0f}, true},
		{2, CommandType::Remove, 2, unused, {}, true},
		{3, CommandType::Impulse, 2, unused, {1.0f, 0.0f, 0.0f}, false}
	}};
	std::array<Frame, 5> recorded{};
	std::array<Frame, 5> replayed{};
	CHECK(runLog(log, recorded), "execute recorded command log");
	CHECK(recorded[0].tick == 1 && recorded[0].count == 2 && recorded[0].bodies[0].body.position[0] == 0.5f &&
		recorded[1].bodies[0].body.position[0] == 1.0f && recorded[1].bodies[0].body.velocity[0] == 0.0f &&
		recorded[2].count == 1 && recorded[2].bodies[0].id == 1, "contact and removal checkpoints");
	CHECK(runLog(log, replayed), "replay recorded command log");
	for (std::size_t index = 0; index < recorded.size(); ++index) {
		CHECK(sameFrame(recorded[index], replayed[index]), "replayed states match at every tick");
	}
	auto invalidLog = log;
	invalidLog[4].expectedSuccess = true;
	CHECK(!runLog(invalidLog, replayed), "unexpected command result detected");
	invalidLog = log;
	invalidLog[4].tick = 1;
	CHECK(!runLog(invalidLog, replayed), "out-of-order command detected");
	auto alteredLog = log;
	alteredLog[2].impulse[0] = 2.0f;
	CHECK(runLog(alteredLog, replayed) && !sameFrame(recorded[0], replayed[0]), "changed command causes divergence");
	std::cout << "Simulation replay checks passed.\n";
	return 0;
}
