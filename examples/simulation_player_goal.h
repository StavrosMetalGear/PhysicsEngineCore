#pragma once

#include "simulation_player_policy.h"

namespace simulation_player {

constexpr float goalX = 0.0f;
constexpr float goalZ = -5.0f;
constexpr float goalRadius = 1.0f;

class Goal {
public:
	Goal(SimulationWorld& world, BodyId player) : owner_(&world), player_(player) {}
	bool completed() const { return completed_; }
	void reset() { completed_ = false; }

	TickResult tick(SimulationWorld& world, int x, int z, bool paused,
		Observer observer = nullptr, void* context = nullptr)
	{
		TickResult rejected;
		if (&world != owner_) return rejected;
		if (paused || completed_) { rejected.result = Result::Paused; return rejected; }
		const auto result = simulation_player::tick(world, player_, x, z, false, observer, context);
		if (result.result == Result::Stepped) {
			SphereBody player{};
			if (world.getSphere(player_, player)) {
				const double dx = static_cast<double>(player.position[0]) - goalX;
				const double dz = static_cast<double>(player.position[2]) - goalZ;
				if (dx * dx + dz * dz <= static_cast<double>(goalRadius) * goalRadius) completed_ = true;
			}
		}
		return result;
	}

private:
	SimulationWorld* owner_;
	BodyId player_;
	bool completed_ = false;
};

}
