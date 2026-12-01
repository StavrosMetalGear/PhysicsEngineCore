#include "simulation_multi_chunk_guard.h"
#include "simulation_replay_file.h"

#include <iostream>
#include <cstring>
#include <utility>

static bool sameFloat(float a, float b)
{
	return std::memcmp(&a, &b, sizeof(a)) == 0;
}

static bool sameVector(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
	for (std::size_t i = 0; i < a.size(); ++i) if (!sameFloat(a[i], b[i])) return false;
	return true;
}

static bool sameEvent(const simulation_replay::Event& a, const simulation_replay::Event& b)
{
	using namespace simulation_replay;
	if (a.action != b.action || a.tick != b.tick) return false;
	switch (a.action) {
	case Action::Add:
		return a.id == b.id && sameVector(a.body.position, b.body.position) && sameVector(a.body.velocity, b.body.velocity) &&
			sameFloat(a.body.radius, b.body.radius) && a.body.isStatic == b.body.isStatic && sameFloat(a.body.mass, b.body.mass);
	case Action::Remove: return a.id == b.id && a.success == b.success;
	case Action::Velocity: return a.id == b.id && a.success == b.success && sameVector(a.vector, b.vector);
	case Action::Step: return a.success == b.success;
	case Action::Guard: return a.chunkIds == b.chunkIds && sameVector(a.vector, b.vector) && a.guardOutcome == b.guardOutcome;
	}
	return false;
}

int main(int argc, char** argv)
{
	using namespace simulation_multi_chunk_guard;
	namespace replay = simulation_replay;
	if (argc > 2) { std::cerr << "Usage: simulation_multi_guard_replay [new-file-path]\n"; return 1; }
	const WorldConfiguration config{8, 0.25f, {}, 1, 0.0f, 0.0f};
	SimulationWorld world(config.capacity, config.fixedStepSeconds, config.gravity);
	replay::Log log; log.configuration = config; log.version = 2;
	std::vector<replay::Frame> recorded;
	auto capture = [&]() {
		replay::Frame frame; frame.tick = world.stepCount(); frame.bodies.resize(world.bodyCount());
		std::size_t count = 0;
		if (!world.copySpheres(frame.bodies.data(), frame.bodies.size(), count) || count != frame.bodies.size()) return false;
		recorded.push_back(std::move(frame)); return true;
	};
	auto add = [&](const SphereBody& body, BodyId expected) {
		replay::Event event; event.action = replay::Action::Add; event.tick = world.stepCount();
		event.body = body; event.id = world.addSphere(body); log.events.push_back(event);
		return event.id == expected && capture();
	};
	auto remove = [&](BodyId id) {
		replay::Event event; event.action = replay::Action::Remove; event.tick = world.stepCount(); event.id = id;
		event.success = world.removeSphere(id); log.events.push_back(event); return event.success && capture();
	};
	Chunk chunk{{SphereBody{{-8.0f, 2.0f, 0.0f}, {}, 0.5f, true},
		SphereBody{{-10.0f, 2.0f, 0.0f}, {}, 0.5f, true}}};
	const SphereBody a{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.25f};
	const SphereBody b{{3.0f, 2.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, 0.25f};
	if (!add(a, 1) || !add(b, 2) || !add(chunk.bodies[0], 3) || !add(chunk.bodies[1], 4)) return 1;
	chunk.owner = &world; chunk.ids = {3, 4};
	auto guard = [&](float maximumX, Result expected) {
		replay::Event event; event.action = replay::Action::Guard; event.tick = world.stepCount();
		event.chunkIds = chunk.ids; event.vector = {-5.0f, maximumX, 0.5f};
		const Result result = guardedStep(world, chunk, -5.0f, maximumX, 0.5f);
		if (result != expected) return false;
		event.guardOutcome = result == Result::Paused ? replay::GuardOutcome::Paused :
			(result == Result::Stepped ? replay::GuardOutcome::Stepped : replay::GuardOutcome::StepFailed);
		log.events.push_back(event); return capture();
	};
	if (!guard(4.0f, Result::Stepped) || !guard(4.0f, Result::Stepped)) return 1;
	std::array<SphereSnapshot, 8> before{}, after{}; std::size_t beforeCount = 0, afterCount = 0;
	if (!world.copySpheres(before.data(), before.size(), beforeCount) ||
		!guard(3.5f, Result::Paused) || world.stepCount() != 2 ||
		!world.copySpheres(after.data(), after.size(), afterCount) || beforeCount != afterCount) return 1;
	for (std::size_t i = 0; i < beforeCount; ++i)
		if (before[i].id != after[i].id || before[i].body.position != after[i].body.position ||
			before[i].body.velocity != after[i].body.velocity || before[i].body.radius != after[i].body.radius ||
			before[i].body.mass != after[i].body.mass || before[i].body.isStatic != after[i].body.isStatic) return 1;
	const SphereBody newA{{8.0f, 2.0f, 0.0f}, {}, 0.5f, true};
	const SphereBody newB{{10.0f, 2.0f, 0.0f}, {}, 0.5f, true};
	SphereBody invalid = newB; invalid.radius = -1.0f;
	if (!add(newA, 5) || !add(invalid, invalidBodyId) || !remove(5) || !active(world, chunk)) return 1;
	if (!add(newA, 6) || !add(newB, 7) || !remove(3) || !remove(4)) return 1;
	chunk.ids = {6, 7};
	if (!guard(6.0f, Result::Stepped) || !guard(6.0f, Result::Stepped)) return 1;
	SphereBody finalA{}, finalB{};
	if (!world.getSphere(1, finalA) || !world.getSphere(2, finalB) || finalA.position[0] != 1.0f ||
		finalB.position[0] != 3.5f || world.stepCount() != 4) return 1;
	std::string bytes, error; replay::Log decoded; std::vector<replay::Frame> frames;
	if (argc == 2) {
		if (!replay::writeNewFile(argv[1], log, error) || !replay::readFile(argv[1], decoded, error)) {
			std::cerr << error << '\n'; return 1;
		}
	} else if (!replay::write(log, bytes) || !replay::read(bytes, decoded)) return 1;
	if (!replay::replay(decoded, frames) || frames.size() != recorded.size()) return 1;
	if (decoded.version != log.version || decoded.configuration.capacity != config.capacity ||
		!sameFloat(decoded.configuration.fixedStepSeconds, config.fixedStepSeconds) ||
		!sameVector(decoded.configuration.gravity, config.gravity) || decoded.configuration.contactIterations != config.contactIterations ||
		!sameFloat(decoded.configuration.restitution, config.restitution) ||
		!sameFloat(decoded.configuration.bounceThreshold, config.bounceThreshold) ||
		decoded.events.size() != log.events.size() || decoded.events.size() != 16 ||
		decoded.events[6].tick != 2 || decoded.events[6].guardOutcome != replay::GuardOutcome::Paused ||
		decoded.events[8].action != replay::Action::Add || decoded.events[8].id != invalidBodyId ||
		decoded.events[9].action != replay::Action::Remove || decoded.events[9].id != 5 ||
		decoded.events[10].id != 6 || decoded.events[14].tick != 2) return 1;
	for (std::size_t i = 0; i < log.events.size(); ++i) if (!sameEvent(log.events[i], decoded.events[i])) return 1;
	replay::Log incorrect = decoded; incorrect.events[8].id = 5;
	std::vector<replay::Frame> unchanged(1); unchanged[0].tick = 123;
	if (replay::replay(incorrect, unchanged) || unchanged.size() != 1 || unchanged[0].tick != 123) return 1;
	for (std::size_t i = 0; i < frames.size(); ++i) {
		if (frames[i].tick != recorded[i].tick || frames[i].bodies.size() != recorded[i].bodies.size()) return 1;
		for (std::size_t j = 0; j < frames[i].bodies.size(); ++j) {
			const auto& x = frames[i].bodies[j]; const auto& y = recorded[i].bodies[j];
			if (x.id != y.id || !sameVector(x.body.position, y.body.position) || !sameVector(x.body.velocity, y.body.velocity) ||
				!sameFloat(x.body.radius, y.body.radius) || !sameFloat(x.body.mass, y.body.mass) || x.body.isStatic != y.body.isStatic) return 1;
		}
	}
	std::cout << "Guard pause, failed staged ADD and recovery recorded in version-2 replay.\n";
	return 0;
}
