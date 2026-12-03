#pragma once

#include "simulation_box_chunks.h"

#include <cmath>

namespace simulation_area_controller {

using namespace physics::experimental;
using simulation_box_chunks::Chunk;
using simulation_box_chunks::Result;

enum class TickResult { Stepped, PausedMissingGeometry, InvalidState, InvalidCommand, StepFailed };

class Controller {
public:
	Controller(SimulationWorld& world, BodyId player, Chunk& source, Chunk& destination)
		: world_(world), player_(player), source_(source), destination_(destination) {}
	Controller(const Controller&) = delete;
	Controller& operator=(const Controller&) = delete;

	Result stageDestination()
	{
		SphereBody player{};
		if (&source_ == &destination_ || !world_.getSphere(player_, player) || player.isStatic ||
			!simulation_box_chunks::active(world_, source_)) return Result::InvalidMapping;
		return simulation_box_chunks::load(world_, destination_);
	}

	TickResult tick(float velocityX, float velocityZ)
	{
		if (!std::isfinite(velocityX) || !std::isfinite(velocityZ) ||
			std::fabs(velocityX) > 2.0f || std::fabs(velocityZ) > 2.0f) return TickResult::InvalidCommand;
		SphereBody player{};
		if (&source_ == &destination_ || !world_.getSphere(player_, player) || player.isStatic ||
			!simulation_box_chunks::active(world_, source_)) return TickResult::InvalidState;
		if (simulation_box_chunks::inactive(destination_)) return TickResult::PausedMissingGeometry;
		if (!simulation_box_chunks::active(world_, destination_)) return TickResult::InvalidState;
		if (!world_.setSphereVelocity(player_, {velocityX, player.velocity[1], velocityZ})) return TickResult::InvalidState;
		return world_.step() ? TickResult::Stepped : TickResult::StepFailed;
	}

private:
	SimulationWorld& world_;
	BodyId player_;
	Chunk& source_;
	Chunk& destination_;
};

}
