#pragma once

#include "simulation_player_goal.h"

#include <array>

namespace simulation_player {

struct CourseRegion { float x; float z; float radius; };
inline constexpr std::array<CourseRegion, 3> courseRegions{{
	{-3.0f, 1.0f, 1.0f}, {3.0f, -2.0f, 1.0f}, {goalX, goalZ, goalRadius}
}};

class Course {
public:
	Course(SimulationWorld& world, BodyId player) : owner_(&world), player_(player) {}
	std::size_t progress() const { return progress_; }
	bool completed() const { return progress_ == courseRegions.size(); }
	void reset() { progress_ = 0; }
	bool owns(const SimulationWorld& world, BodyId player) const { return owner_ == &world && player_ == player; }
	void replacePlayer(BodyId player) { player_ = player; reset(); }

	TickResult tick(SimulationWorld& world, int x, int z, bool paused,
		Observer observer = nullptr, void* context = nullptr)
	{
		TickResult result;
		if (&world != owner_) return result;
		if (paused || completed()) { result.result = Result::Paused; return result; }
		result = simulation_player::tick(world, player_, x, z, false, observer, context);
		if (result.result == Result::Stepped) {
			SphereBody player{};
			if (world.getSphere(player_, player)) {
				const auto& region = courseRegions[progress_];
				const double dx = static_cast<double>(player.position[0]) - region.x;
				const double dz = static_cast<double>(player.position[2]) - region.z;
				if (dx * dx + dz * dz <= static_cast<double>(region.radius) * region.radius) ++progress_;
			}
		}
		return result;
	}

private:
	SimulationWorld* owner_;
	BodyId player_;
	std::size_t progress_ = 0;
};

}
