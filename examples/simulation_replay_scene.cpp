#include "simulation_replay_file.h"

#include <iostream>
#include <utility>

int main(int argc, char** argv)
{
	using namespace simulation_replay;
	if (argc > 2) { std::cerr << "Usage: simulation_replay_scene_example [new-file-path]\n"; return 1; }
	const WorldConfiguration config{6, 0.25f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f};
	SimulationWorld world(config.capacity, config.fixedStepSeconds, config.gravity);
	Log log; log.configuration = config;
	std::vector<Frame> recorded;
	bool captured = true;
	auto capture = [&]() {
		Frame f; f.tick = world.stepCount(); f.bodies.resize(world.bodyCount());
		std::size_t count = 0;
		if (!world.copySpheres(f.bodies.data(), f.bodies.size(), count) || count != f.bodies.size()) { captured = false; return false; }
		recorded.push_back(std::move(f)); return true;
	};
	auto add = [&](const SphereBody& body) {
		Event e; e.action = Action::Add; e.tick = world.stepCount(); e.body = body; e.id = world.addSphere(body);
		log.events.push_back(e); return capture() ? e.id : invalidBodyId;
	};
	auto remove = [&](BodyId id) {
		Event e; e.action = Action::Remove; e.tick = world.stepCount(); e.id = id; e.success = world.removeSphere(id);
		log.events.push_back(e); return capture() && e.success;
	};
	const SphereBody player{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody companion{{0.0f, 2.0f, -2.0f}, {0.5f, 0.0f, 0.0f}, 0.5f};
	const SphereBody oldA{{2.0f, 2.0f, 4.0f}, {}, 0.5f, true};
	const SphereBody oldB{{2.0f, 2.0f, -4.0f}, {}, 0.5f, true};
	const SphereBody newA{{6.0f, 2.0f, 4.0f}, {}, 0.5f, true};
	SphereBody invalid = oldB; invalid.radius = -1.0f;
	if (add(player) != 1 || add(oldA) != 2 || add(oldB) != 3 || add(companion) != 4) return 1;
	auto steps = [&](int count) {
		for (int i = 0; i < count; ++i) {
			Event step; step.action = Action::Step; step.tick = world.stepCount(); step.success = world.step();
			log.events.push_back(step); if (!step.success || !capture()) return false;
		}
		return true;
	};
	if (!steps(4) || add(newA) != 5) return 1;
	if (add(invalid) != invalidBodyId || !captured || !remove(5)) return 1;
	if (add(newA) != 6 || add(oldB) != 7 || !remove(2) || !remove(3)) return 1;
	if (!steps(8)) return 1;
	SphereBody finalPlayer{}, finalCompanion{};
	if (!world.getSphere(1, finalPlayer) || finalPlayer.position[0] != 3.0f ||
		!world.getSphere(4, finalCompanion) || finalCompanion.position[0] != 1.5f || world.stepCount() != 12) return 1;
	if (!remove(4)) return 1;
	Event stale; stale.action = Action::Remove; stale.tick = world.stepCount(); stale.id = 4;
	stale.success = world.removeSphere(stale.id); log.events.push_back(stale);
	if (stale.success || !capture()) return 1;
	const SphereBody replacement{{-1.0f, 2.0f, -2.0f}, {0.5f, 0.0f, 0.0f}, 0.5f};
	if (add(replacement) != 8 || !steps(2)) return 1;
	SphereBody finalReplacement{};
	if (!world.getSphere(8, finalReplacement) || finalReplacement.position[0] != -0.75f || world.stepCount() != 14) return 1;
	std::string bytes;
	Log decoded;
	std::vector<Frame> replayed;
	if (argc == 2) {
		std::string error;
		if (!writeNewFile(argv[1], log, error)) { std::cerr << error << '\n'; return 1; }
		if (!readFile(argv[1], decoded, error)) { std::cerr << error << '\n'; return 1; }
	} else if (!write(log, bytes) || !read(bytes, decoded)) return 1;
	if (!replay(decoded, replayed) || replayed.size() != recorded.size()) return 1;
	for (std::size_t i = 0; i < recorded.size(); ++i) {
		if (recorded[i].tick != replayed[i].tick || recorded[i].bodies.size() != replayed[i].bodies.size()) return 1;
		for (std::size_t j = 0; j < recorded[i].bodies.size(); ++j) {
			const auto& a = recorded[i].bodies[j]; const auto& b = replayed[i].bodies[j];
			if (a.id != b.id || a.body.position != b.body.position || a.body.velocity != b.body.velocity ||
				a.body.radius != b.body.radius || a.body.isStatic != b.body.isStatic || a.body.mass != b.body.mass) return 1;
		}
	}
	std::cout << "Recorded and replayed chunk rollback and recovery.\n";
	return 0;
}
