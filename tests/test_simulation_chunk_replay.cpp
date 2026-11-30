#include "examples/simulation_chunks.h"

#include <array>
#include <iostream>
#include <limits>

using namespace physics::experimental;
using namespace simulation_chunks;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

enum class Action { LoadA, InvalidSwitch, Step, SwitchAB, SwitchBA, UnloadA, FailedStep, Recover };
struct Command { std::uint64_t tick; Action action; bool expected; };
struct Frame {
	std::uint64_t tick;
	std::size_t count;
	std::array<SphereSnapshot, 5> bodies;
	std::array<BodyId, 2> a;
	std::array<BodyId, 2> b;
};

Chunk makeChunk(float x)
{
	return {{SphereBody{{x, 2.0f, 2.0f}, {}, 0.5f, true},
		SphereBody{{x, 2.0f, -2.0f}, {}, 0.5f, true}}};
}

bool sameFrame(const Frame& a, const Frame& b)
{
	if (a.tick != b.tick || a.count != b.count || a.a != b.a || a.b != b.b) return false;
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
	SimulationWorld world(5, 2.0f, {0.0f, 0.0f, 0.0f});
	const BodyId player = world.addSphere({{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
	Chunk a = makeChunk(2.0f), b = makeChunk(6.0f), bad = makeChunk(10.0f);
	bad.bodies[1].radius = -1.0f;
	if (!player) return false;
	for (std::size_t i = 0; i < N; ++i) {
		if (world.stepCount() != log[i].tick) return false;
		bool success = false;
		switch (log[i].action) {
		case Action::LoadA: success = load(world, a); break;
		case Action::InvalidSwitch: success = switchChunk(world, a, bad); break;
		case Action::Step: success = world.step(); break;
		case Action::SwitchAB: success = switchChunk(world, a, b); break;
		case Action::SwitchBA: success = switchChunk(world, b, a); break;
		case Action::UnloadA: success = unload(world, a); break;
		case Action::FailedStep:
			if (!world.setSphereVelocity(player, {std::numeric_limits<float>::max(), 0.0f, 0.0f})) return false;
			success = world.step();
			break;
		case Action::Recover: success = world.setSphereVelocity(player, {1.0f, 0.0f, 0.0f}); break;
		}
		if (success != log[i].expected) return false;
		Frame& frame = frames[i];
		frame.tick = world.stepCount();
		frame.a = a.ids;
		frame.b = b.ids;
		if (!world.copySpheres(frame.bodies.data(), frame.bodies.size(), frame.count) || frame.count > frame.bodies.size()) return false;
	}
	return true;
}

}

int main()
{
	const std::array<Command, 9> log{{
		{0, Action::LoadA, true}, {0, Action::InvalidSwitch, false}, {0, Action::Step, true},
		{1, Action::SwitchAB, true}, {1, Action::Step, true}, {2, Action::SwitchBA, true},
		{2, Action::FailedStep, false}, {2, Action::Recover, true}, {2, Action::UnloadA, true}
	}};
	std::array<Frame, log.size()> first{}, second{};
	CHECK(run(log, first) && run(log, second), "execute and replay chunk log");
	for (std::size_t i = 0; i < log.size(); ++i) CHECK(sameFrame(first[i], second[i]), "matching frames");
	CHECK(first[0].a == (std::array<BodyId, 2>{2, 3}) && first[1].a == first[0].a &&
		first[3].b == (std::array<BodyId, 2>{5, 6}) && first[5].a == (std::array<BodyId, 2>{7, 8}) &&
		first[6].tick == 2 && first[8].count == 1, "rollback consumed id and transitions replay correctly");
	auto altered = log;
	altered[3].tick = 2;
	CHECK(!run(altered, second), "out-of-order tick rejected");
	altered = log;
	altered[1].expected = true;
	CHECK(!run(altered, second), "wrong failure expectation rejected");
	std::cout << "Simulation chunk replay checks passed.\n";
	return 0;
}
