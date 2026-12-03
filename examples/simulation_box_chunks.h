#pragma once

#include "experimental/SimulationWorld.h"

#include <array>
#include <cmath>

namespace simulation_box_chunks {

using namespace physics::experimental;
constexpr std::size_t chunkSize = 2;

struct Chunk {
	std::array<StaticBox, chunkSize> boxes;
	std::array<BodyId, chunkSize> ids{};
	SimulationWorld* owner = nullptr;
};

enum class Result { Success, InvalidMapping, Capacity, InvalidGeometry, Blocked, AddFailed };

inline bool active(const SimulationWorld& world, const Chunk& chunk)
{
	if (chunk.owner != &world) return false;
	for (std::size_t i = 0; i < chunkSize; ++i) {
		StaticBox box{};
		if (chunk.ids[i] == invalidBodyId || !world.getStaticBox(chunk.ids[i], box) ||
			box.minimum != chunk.boxes[i].minimum || box.maximum != chunk.boxes[i].maximum) return false;
		for (std::size_t j = 0; j < i; ++j) if (chunk.ids[i] == chunk.ids[j]) return false;
	}
	return true;
}

inline bool inactive(const Chunk& chunk)
{
	if (chunk.owner != nullptr) return false;
	for (BodyId id : chunk.ids) if (id != invalidBodyId) return false;
	return true;
}

inline bool valid(const StaticBox& box)
{
	for (std::size_t axis = 0; axis < 3; ++axis)
		if (!std::isfinite(box.minimum[axis]) || !std::isfinite(box.maximum[axis]) ||
			box.minimum[axis] >= box.maximum[axis]) return false;
	return true;
}

inline Result load(SimulationWorld& world, Chunk& chunk)
{
	if (!inactive(chunk)) return Result::InvalidMapping;
	const std::size_t capacity = world.configuration().capacity;
	if (world.bodyCount() > capacity || chunkSize > capacity - world.bodyCount()) return Result::Capacity;
	std::array<BodyId, chunkSize> added{};
	auto rollback = [&]() { for (BodyId id : added) if (id != invalidBodyId) world.removeStaticBox(id); };
	try {
		for (std::size_t i = 0; i < chunkSize; ++i) {
			const StaticBox& box = chunk.boxes[i];
			if (!valid(box)) { rollback(); return Result::InvalidGeometry; }
			std::size_t matches = 0;
			if (!world.queryAabb(box.minimum, box.maximum, nullptr, 0, matches)) {
				rollback(); return Result::InvalidGeometry;
			}
			if (matches != 0) { rollback(); return Result::Blocked; }
			added[i] = world.addStaticBox(box);
			if (added[i] == invalidBodyId) { rollback(); return Result::AddFailed; }
		}
	} catch (...) {
		rollback();
		throw;
	}
	chunk.ids = added;
	chunk.owner = &world;
	return Result::Success;
}

inline Result unload(SimulationWorld& world, Chunk& chunk)
{
	if (!active(world, chunk)) return Result::InvalidMapping;
	for (BodyId id : chunk.ids) world.removeStaticBox(id);
	chunk.ids = {};
	chunk.owner = nullptr;
	return Result::Success;
}

inline Result transition(SimulationWorld& world, Chunk& from, Chunk& to)
{
	if (&from == &to || !active(world, from) || !inactive(to)) return Result::InvalidMapping;
	const Result result = load(world, to);
	if (result != Result::Success) return result;
	unload(world, from);
	return Result::Success;
}

}
