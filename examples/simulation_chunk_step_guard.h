#pragma once

#include "simulation_chunks.h"

#include <algorithm>
#include <array>
#include <cfenv>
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
	if (!std::numeric_limits<float>::is_iec559 || std::fegetround() != FE_TONEAREST) return Result::Paused;
	const WorldConfiguration config = world.configuration();
	if (config.gravity != std::array<float, 3>{0.0f, 0.0f, 0.0f}) return Result::Paused;
	std::size_t boxCount = 0;
	if (!world.copyStaticBoxes(nullptr, 0, boxCount) || boxCount != 0) return Result::Paused;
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
	const float endpointLow = std::nextafter(endpoint, -std::numeric_limits<float>::infinity());
	const float endpointHigh = std::nextafter(endpoint, std::numeric_limits<float>::infinity());
	if (!std::isfinite(endpointLow) || !std::isfinite(endpointHigh)) return Result::Paused;
	const double exactEndpoint = static_cast<double>(body.position[0]) +
		static_cast<double>(body.velocity[0]) * config.fixedStepSeconds;
	const double lowerEndpoint = (std::min)(static_cast<double>(endpointLow), exactEndpoint);
	const double upperEndpoint = (std::max)(static_cast<double>(endpointHigh), exactEndpoint);
	if (!std::isfinite(exactEndpoint) ||
		lowerEndpoint < static_cast<double>(body.position[0]) - maximumDisplacement ||
		upperEndpoint > static_cast<double>(body.position[0]) + maximumDisplacement) return Result::Paused;
	const double negativeInfinity = -std::numeric_limits<double>::infinity();
	const double positiveInfinity = std::numeric_limits<double>::infinity();
	const double low = std::nextafter((std::min)(static_cast<double>(body.position[0]), lowerEndpoint) - body.radius, negativeInfinity);
	const double high = std::nextafter((std::max)(static_cast<double>(body.position[0]), upperEndpoint) + body.radius, positiveInfinity);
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
