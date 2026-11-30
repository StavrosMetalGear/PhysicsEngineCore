#pragma once

#include "experimental/SimulationWorld.h"

#include <array>

namespace simulation_chunks {

using namespace physics::experimental;
constexpr std::size_t chunkSize = 2;

struct Chunk {
	std::array<SphereBody, chunkSize> bodies;
	std::array<BodyId, chunkSize> ids{};
	SimulationWorld* owner = nullptr;
};

inline bool active(const SimulationWorld& world, const Chunk& chunk)
{
	if (chunk.owner != &world) return false;
	for (std::size_t i = 0; i < chunkSize; ++i) {
		SphereBody body{};
		if (chunk.ids[i] == invalidBodyId || !world.getSphere(chunk.ids[i], body) || !body.isStatic) return false;
		for (std::size_t j = 0; j < i; ++j) if (chunk.ids[i] == chunk.ids[j]) return false;
	}
	return true;
}

inline bool load(SimulationWorld& world, Chunk& chunk)
{
	if (chunk.owner != nullptr) return false;
	for (BodyId id : chunk.ids) if (id != invalidBodyId) return false;
	const std::size_t capacity = world.configuration().capacity;
	if (world.bodyCount() > capacity || chunkSize > capacity - world.bodyCount()) return false;
	std::array<BodyId, chunkSize> added{};
	for (std::size_t i = 0; i < chunkSize; ++i) {
		if (chunk.bodies[i].isStatic) added[i] = world.addSphere(chunk.bodies[i]);
		if (added[i] == invalidBodyId) {
			for (std::size_t j = 0; j < i; ++j) world.removeSphere(added[j]);
			return false;
		}
	}
	chunk.ids = added;
	chunk.owner = &world;
	return true;
}

inline bool unload(SimulationWorld& world, Chunk& chunk)
{
	if (!active(world, chunk)) return false;
	for (BodyId id : chunk.ids) world.removeSphere(id);
	chunk.ids = {};
	chunk.owner = nullptr;
	return true;
}

inline bool switchChunk(SimulationWorld& world, Chunk& from, Chunk& to)
{
	if (&from == &to || !active(world, from) || !load(world, to)) return false;
	if (!unload(world, from)) {
		unload(world, to);
		return false;
	}
	return true;
}

}
