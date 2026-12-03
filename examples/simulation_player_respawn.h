#pragma once

#include "simulation_player_course.h"
#include "simulation_player_recording.h"

namespace simulation_player {

inline constexpr SphereBody playerSpawn{{0.0f, 0.5f, 2.0f}, {}, 0.5f};

enum class RespawnResult { Respawned, Blocked, Stale, WrongWorld, RecordingFull, AddFailed, RemoveFailed, RollbackFailed };

struct PlayerMapping {
	SimulationWorld* owner;
	BodyId id;
};

inline RespawnResult respawn(SimulationWorld& world, PlayerMapping& player, Course& course, Recording& recording)
{
	if (player.owner != &world) return RespawnResult::WrongWorld;
	SphereBody current{};
	if (!course.owns(world, player.id) || !world.getSphere(player.id, current) || current.isStatic)
		return RespawnResult::Stale;
	std::size_t matches = 0;
	if (!world.querySphere(playerSpawn.position, playerSpawn.radius, nullptr, 0, matches, player.id) || matches != 0)
		return RespawnResult::Blocked;
	if (!recording.good() || !recording.room(3)) return RespawnResult::RecordingFull;
	simulation_replay::Event add;
	add.action = simulation_replay::Action::Add; add.tick = world.stepCount(); add.body = playerSpawn;
	add.id = world.addSphere(playerSpawn); recording.append(add, world);
	if (add.id == invalidBodyId) return RespawnResult::AddFailed;
	simulation_replay::Event remove;
	remove.action = simulation_replay::Action::Remove; remove.tick = world.stepCount(); remove.id = player.id;
	remove.success = world.removeSphere(player.id); recording.append(remove, world);
	if (!remove.success) {
		simulation_replay::Event rollback;
		rollback.action = simulation_replay::Action::Remove; rollback.tick = world.stepCount(); rollback.id = add.id;
		rollback.success = world.removeSphere(add.id); recording.append(rollback, world);
		return rollback.success ? RespawnResult::RemoveFailed : RespawnResult::RollbackFailed;
	}
	player.id = add.id;
	course.replacePlayer(add.id);
	return RespawnResult::Respawned;
}

}
