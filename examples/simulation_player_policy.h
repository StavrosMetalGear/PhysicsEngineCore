#pragma once

#include "simulation_replay.h"

#include <cmath>

namespace simulation_player {

using namespace physics::experimental;
using simulation_replay::Action;
using simulation_replay::Event;

enum class Result { Paused, Rejected, VelocityFailed, StepFailed, Stepped };
struct TickResult {
	Result result = Result::Rejected;
	Event events[2]{};
	unsigned int count = 0;
};

using Observer = void (*)(void*, const Event&, const SimulationWorld&);

inline TickResult tick(SimulationWorld& world, BodyId player, int x, int z, bool paused,
	Observer observer = nullptr, void* context = nullptr)
{
	TickResult out;
	if (paused) { out.result = Result::Paused; return out; }
	if (x < -1 || x > 1 || z < -1 || z > 1) return out;
	SphereBody body{};
	if (!world.getSphere(player, body) || body.isStatic) return out;
	const float scale = x != 0 && z != 0 ? 3.0f / std::sqrt(2.0f) : 3.0f;
	Event& velocity = out.events[out.count++];
	velocity.action = Action::Velocity;
	velocity.tick = world.stepCount();
	velocity.id = player;
	velocity.vector = {scale * x, body.velocity[1], scale * z};
	velocity.success = world.setSphereVelocity(player, velocity.vector);
	if (observer) observer(context, velocity, world);
	if (!velocity.success) { out.result = Result::VelocityFailed; return out; }
	Event& step = out.events[out.count++];
	step.action = Action::Step;
	step.tick = world.stepCount();
	step.success = world.step();
	if (observer) observer(context, step, world);
	out.result = step.success ? Result::Stepped : Result::StepFailed;
	return out;
}

}
