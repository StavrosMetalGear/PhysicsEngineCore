#pragma once

#include "simulation_player_recording.h"

namespace simulation_player {

using namespace physics::experimental;

enum class ObstacleResult { Removed, Restored, Blocked, Stale, WrongWorld, RecordingFull, CommandFailed };

struct Obstacle {
	SimulationWorld* owner;
	SphereBody authored;
	BodyId id;
};

inline ObstacleResult toggleObstacle(SimulationWorld& world, Obstacle& obstacle, Recording& recording)
{
	if (obstacle.owner != &world) return ObstacleResult::WrongWorld;
	if (!obstacle.authored.isStatic) return ObstacleResult::Stale;
	if (obstacle.id != invalidBodyId) {
		SphereBody current{};
		if (!world.getSphere(obstacle.id, current) || !current.isStatic || current.position != obstacle.authored.position ||
			current.velocity != obstacle.authored.velocity || current.radius != obstacle.authored.radius ||
			current.mass != obstacle.authored.mass) return ObstacleResult::Stale;
		if (!recording.good() || !recording.room(1)) return ObstacleResult::RecordingFull;
		simulation_replay::Event event;
		event.action = simulation_replay::Action::Remove; event.tick = world.stepCount(); event.id = obstacle.id;
		event.success = world.removeSphere(obstacle.id);
		recording.append(event, world);
		if (!event.success) return ObstacleResult::CommandFailed;
		obstacle.id = invalidBodyId;
		return ObstacleResult::Removed;
	}
	std::size_t matches = 0;
	if (!world.querySphere(obstacle.authored.position, obstacle.authored.radius, nullptr, 0, matches) || matches != 0)
		return ObstacleResult::Blocked;
	if (!recording.good() || !recording.room(1)) return ObstacleResult::RecordingFull;
	simulation_replay::Event event;
	event.action = simulation_replay::Action::Add; event.tick = world.stepCount(); event.body = obstacle.authored;
	event.id = world.addSphere(obstacle.authored);
	recording.append(event, world);
	if (event.id == invalidBodyId) return ObstacleResult::CommandFailed;
	obstacle.id = event.id;
	return ObstacleResult::Restored;
}

}
