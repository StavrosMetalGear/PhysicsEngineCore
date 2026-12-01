#include "simulation_replay_file.h"

#include <cstring>
#include <iostream>
#include <utility>

namespace replay = simulation_replay;
using namespace simulation_replay;

static bool sameFloat(float a, float b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }
static bool sameVector(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
	for (std::size_t i = 0; i < a.size(); ++i) if (!sameFloat(a[i], b[i])) return false;
	return true;
}
static bool sameBody(const SphereBody& a, const SphereBody& b)
{
	return sameVector(a.position, b.position) && sameVector(a.velocity, b.velocity) &&
		sameFloat(a.radius, b.radius) && a.isStatic == b.isStatic && sameFloat(a.mass, b.mass);
}
static bool sameEvent(const Event& a, const Event& b)
{
	if (a.action != b.action || a.tick != b.tick) return false;
	switch (a.action) {
	case Action::Add: return a.id == b.id && sameBody(a.body, b.body);
	case Action::Remove: return a.id == b.id && a.success == b.success;
	case Action::Velocity: return a.id == b.id && sameVector(a.vector, b.vector) && a.success == b.success;
	case Action::Step: return a.success == b.success;
	case Action::Guard: return a.chunkIds == b.chunkIds && sameVector(a.vector, b.vector) && a.guardOutcome == b.guardOutcome;
	}
	return false;
}

int main(int argc, char** argv)
{
	if (argc > 2) { std::cerr << "Usage: simulation_player_replay [new-file-path]\n"; return 1; }
	WorldConfiguration config{2, 0.125f, {0.0f, -8.0f, 0.0f}, 4, 0.0f, 0.0f};
	SimulationWorld world(config.capacity, config.fixedStepSeconds, config.gravity, config.contactIterations);
	Log log; log.configuration = config;
	std::vector<Frame> recorded;
	auto capture = [&]() {
		Frame f; f.tick = world.stepCount(); f.bodies.resize(world.bodyCount()); std::size_t count = 0;
		if (!world.copySpheres(f.bodies.data(), f.bodies.size(), count) || count != f.bodies.size()) return false;
		recorded.push_back(std::move(f)); return true;
	};
	auto add = [&](SphereBody body, BodyId expected) {
		Event e; e.action = Action::Add; e.tick = world.stepCount(); e.body = body; e.id = world.addSphere(body);
		log.events.push_back(e); return e.id == expected && capture();
	};
	auto velocity = [&](BodyId id, std::array<float, 3> input, bool expected) {
		Event e; e.action = Action::Velocity; e.tick = world.stepCount(); e.id = id; e.vector = input;
		e.success = world.setSphereVelocity(id, input); log.events.push_back(e);
		return e.success == expected && capture();
	};
	auto remove = [&](BodyId id, bool expected) {
		Event e; e.action = Action::Remove; e.tick = world.stepCount(); e.id = id; e.success = world.removeSphere(id);
		log.events.push_back(e); return e.success == expected && capture();
	};
	auto steps = [&](int n) {
		for (int i = 0; i < n; ++i) {
			Event e; e.action = Action::Step; e.tick = world.stepCount(); e.success = world.step(); log.events.push_back(e);
			if (!e.success || !capture()) return false;
		}
		return true;
	};
	if (!add({{0.0f, 0.5f, 0.0f}, {}, 0.5f}, 1) ||
		!add({{2.0f, 0.5f, 0.0f}, {}, 0.5f, true}, 2) || !velocity(1, {2.0f, 0.0f, 0.0f}, true) || !steps(4)) return 1;
	SphereBody player{};
	if (!world.getSphere(1, player) || player.position[0] != 1.0f || player.velocity[0] != 0.0f) return 1;
	if (!remove(2, true) || !remove(2, false) || !velocity(2, {2.0f, 0.0f, 0.0f}, false) ||
		world.stepCount() != 4 || !velocity(1, {2.0f, 0.0f, 0.0f}, true) || !steps(4)) return 1;
	if (!world.getSphere(1, player) || player.position[0] != 2.0f || world.stepCount() != 8) return 1;
	std::string bytes, error; Log decoded; std::vector<Frame> frames;
	if (argc == 2) {
		if (!writeNewFile(argv[1], log, error) || !readFile(argv[1], decoded, error)) { std::cerr << error << '\n'; return 1; }
	} else if (!write(log, bytes) || !read(bytes, decoded)) return 1;
	if (decoded.version != log.version || decoded.events.size() != log.events.size() ||
		decoded.configuration.capacity != config.capacity || !sameFloat(decoded.configuration.fixedStepSeconds, config.fixedStepSeconds) ||
		!sameVector(decoded.configuration.gravity, config.gravity) || decoded.configuration.contactIterations != config.contactIterations ||
		!sameFloat(decoded.configuration.restitution, config.restitution) || !sameFloat(decoded.configuration.bounceThreshold, config.bounceThreshold) ||
		!replay::replay(decoded, frames) || frames.size() != recorded.size()) return 1;
	for (std::size_t i = 0; i < frames.size(); ++i) {
		if (!sameEvent(log.events[i], decoded.events[i]) || frames[i].tick != recorded[i].tick ||
			frames[i].bodies.size() != recorded[i].bodies.size()) return 1;
		for (std::size_t j = 0; j < frames[i].bodies.size(); ++j)
			if (frames[i].bodies[j].id != recorded[i].bodies[j].id || !sameBody(frames[i].bodies[j].body, recorded[i].bodies[j].body)) return 1;
	}
	std::cout << "Player stopped at obstacle; stale commands rejected; movement recovered and replay matched.\n";
	return 0;
}
