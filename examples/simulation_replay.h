#pragma once

#include "experimental/SimulationWorld.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace simulation_replay {

using namespace physics::experimental;
constexpr std::size_t maxBytes = 1024 * 1024;
constexpr std::size_t maxEvents = 10000;
constexpr std::size_t maxBodies = 4096;

enum class Action { Add, Remove, Velocity, Step, Guard };
enum class GuardOutcome { Paused, Stepped, StepFailed };
struct Event {
	Action action = Action::Step;
	std::uint64_t tick = 0;
	BodyId id = invalidBodyId;
	SphereBody body{};
	std::array<float, 3> vector{};
	bool success = false;
	std::array<BodyId, 2> chunkIds{};
	GuardOutcome guardOutcome = GuardOutcome::Paused;
};
struct Log {
	WorldConfiguration configuration{};
	std::vector<Event> events;
	unsigned int version = 1;
};
struct Frame {
	std::uint64_t tick = 0;
	std::vector<SphereSnapshot> bodies;
};

bool write(const Log& log, std::string& output);
bool read(const std::string& input, Log& output);
bool replay(const Log& log, std::vector<Frame>& output);

}
