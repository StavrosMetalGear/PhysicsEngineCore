#include "examples/simulation_chunk_step_guard.h"

#include <array>
#include <iostream>

using namespace simulation_chunk_step_guard;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

enum class Action { StepFirst, FailedLoad, RemoveBlocker, Switch, StepSecond };
struct Command { std::uint64_t tick; Action action; bool expected; };
struct Frame { std::uint64_t tick; std::size_t count; std::array<SphereSnapshot, 5> bodies; std::array<BodyId, 2> first, second; };

bool sameFrame(const Frame& a, const Frame& b)
{
	if (a.tick != b.tick || a.count != b.count || a.first != b.first || a.second != b.second) return false;
	for (std::size_t i = 0; i < a.count; ++i) {
		const auto& x = a.bodies[i]; const auto& y = b.bodies[i];
		if (x.id != y.id || x.body.position != y.body.position || x.body.velocity != y.body.velocity ||
			x.body.radius != y.body.radius || x.body.isStatic != y.body.isStatic || x.body.mass != y.body.mass) return false;
	}
	return true;
}

template <std::size_t N>
bool run(const std::array<Command, N>& log, std::array<Frame, N>& frames)
{
	SimulationWorld world(5, 0.25f, {0.0f, 0.0f, 0.0f});
	Chunk first{{SphereBody{{-4.0f, 2.0f, 4.0f}, {}, 0.5f, true}, SphereBody{{-6.0f, 2.0f, 4.0f}, {}, 0.5f, true}}};
	Chunk second{{SphereBody{{8.0f, 2.0f, 4.0f}, {}, 0.5f, true}, SphereBody{{10.0f, 2.0f, 4.0f}, {}, 0.5f, true}}};
	const BodyId player = world.addSphere({{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId blocker = world.addSphere({{30.0f, 2.0f, 4.0f}, {}, 0.5f, true});
	if (!player || !blocker || !load(world, first)) return false;
	for (std::size_t i = 0; i < N; ++i) {
		if (world.stepCount() != log[i].tick) return false;
		bool success = false;
		switch (log[i].action) {
		case Action::StepFirst: success = guardedStep(world, first, player, -4.0f, 2.0f, 0.5f) == Result::Stepped; break;
		case Action::FailedLoad: case Action::Switch: success = switchChunk(world, first, second); break;
		case Action::RemoveBlocker: success = world.removeSphere(blocker); break;
		case Action::StepSecond: success = guardedStep(world, second, player, 0.0f, 6.0f, 0.5f) == Result::Stepped; break;
		}
		if (success != log[i].expected) return false;
		Frame& f = frames[i]; f.tick = world.stepCount(); f.first = first.ids; f.second = second.ids;
		if (!world.copySpheres(f.bodies.data(), f.bodies.size(), f.count) || f.count > f.bodies.size()) return false;
	}
	return true;
}

}

int main()
{
	const std::array<Command, 10> log{{
		{0, Action::StepFirst, true}, {1, Action::StepFirst, true}, {2, Action::StepFirst, true},
		{3, Action::StepFirst, true}, {4, Action::StepFirst, true}, {5, Action::StepFirst, false},
		{5, Action::FailedLoad, false}, {5, Action::RemoveBlocker, true},
		{5, Action::Switch, true}, {5, Action::StepSecond, true}
	}};
	std::array<Frame, log.size()> first{}, replay{};
	CHECK(run(log, first) && run(log, replay), "execute and replay policy");
	for (std::size_t i = 0; i < log.size(); ++i) CHECK(sameFrame(first[i], replay[i]), "replayed frames");
	CHECK(sameFrame(first[4], first[5]) && sameFrame(first[5], first[6]) &&
		first[8].second == (std::array<BodyId, 2>{5, 6}) && first[9].tick == 6 &&
		first[9].bodies[0].body.position[0] == 1.5f, "paused tick, failed load, recovery");
	auto invalid = log; invalid[6].tick = 6;
	CHECK(!run(invalid, replay), "incorrect tick rejected");
	invalid = log; invalid[6].expected = true;
	CHECK(!run(invalid, replay), "incorrect load outcome rejected");
	std::cout << "Guarded streaming replay checks passed.\n";
	return 0;
}
