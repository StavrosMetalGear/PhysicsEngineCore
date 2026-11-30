#pragma once

#include "simulation_chunks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace simulation_chunk_step_guard {

using namespace physics::experimental;
using namespace simulation_chunks;

enum class Result { Stepped, Paused, StepFailed };

inline Result guardedStep(SimulationWorld& world, const Chunk& chunk, BodyId player,
	float minimumX, float maximumX, float maximumDisplacement)
{
	if (!std::isfinite(minimumX) || !std::isfinite(maximumX) || minimumX >= maximumX ||
		!std::isfinite(maximumDisplacement) || maximumDisplacement <= 0.0f || !active(world, chunk)) return Result::Paused;
	const WorldConfiguration config = world.configuration();
	if (config.gravity != std::array<float, 3>{0.0f, 0.0f, 0.0f}) return Result::Paused;
	std::array<SphereSnapshot, 16> snapshot{};
	std::size_t count = 0;
	if (!world.copySpheres(snapshot.data(), snapshot.size(), count) || count > snapshot.size()) return Result::Paused;
	SphereBody body{};
	bool found = false;
	for (std::size_t i = 0; i < count; ++i) {
		if (!snapshot[i].body.isStatic) {
			if (found || snapshot[i].id != player) return Result::Paused;
			body = snapshot[i].body;
			found = true;
		}
	}
	if (!found || body.velocity[1] != 0.0f || body.velocity[2] != 0.0f || body.position[1] <= body.radius)
		return Result::Paused;
	const float displacement = body.velocity[0] * config.fixedStepSeconds;
	const float endpoint = body.position[0] + displacement;
	if (!std::isfinite(displacement) || !std::isfinite(endpoint) || std::fabs(displacement) > maximumDisplacement)
		return Result::Paused;
	const double negativeInfinity = -std::numeric_limits<double>::infinity();
	const double positiveInfinity = std::numeric_limits<double>::infinity();
	const double low = std::nextafter(static_cast<double>((std::min)(body.position[0], endpoint)) - body.radius, negativeInfinity);
	const double high = std::nextafter(static_cast<double>((std::max)(body.position[0], endpoint)) + body.radius, positiveInfinity);
	if (low <= minimumX || high >= maximumX) return Result::Paused;
	for (std::size_t i = 0; i < count; ++i) {
		const SphereBody& obstacle = snapshot[i].body;
		if (!obstacle.isStatic) continue;
		const double obstacleLow = std::nextafter(static_cast<double>(obstacle.position[0]) - obstacle.radius, negativeInfinity);
		const double obstacleHigh = std::nextafter(static_cast<double>(obstacle.position[0]) + obstacle.radius, positiveInfinity);
		if (low <= obstacleHigh && high >= obstacleLow) return Result::Paused;
	}
	return world.step() ? Result::Stepped : Result::StepFailed;
}

}
