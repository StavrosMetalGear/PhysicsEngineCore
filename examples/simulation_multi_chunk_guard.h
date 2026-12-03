#pragma once

#include "simulation_chunk_step_guard.h"

namespace simulation_multi_chunk_guard {

using namespace simulation_chunk_step_guard;

inline Result guardedStep(SimulationWorld& world, const Chunk& chunk,
	float minimumX, float maximumX, float maximumDisplacement)
{
	if (!std::isfinite(minimumX) || !std::isfinite(maximumX) || minimumX >= maximumX ||
		!std::isfinite(maximumDisplacement) || maximumDisplacement <= 0.0f || !active(world, chunk) ||
		!std::numeric_limits<float>::is_iec559 || std::fegetround() != FE_TONEAREST) return Result::Paused;
	const WorldConfiguration config = world.configuration();
	if (config.gravity != std::array<float, 3>{0.0f, 0.0f, 0.0f}) return Result::Paused;
	std::size_t boxCount = 0;
	if (!world.copyStaticBoxes(nullptr, 0, boxCount) || boxCount != 0) return Result::Paused;
	std::array<SphereSnapshot, 16> snapshot{};
	std::array<double, 16> low{}, high{};
	std::size_t count = 0, dynamicCount = 0;
	if (!world.copySpheres(snapshot.data(), snapshot.size(), count) || count > snapshot.size()) return Result::Paused;
	const double negativeInfinity = -std::numeric_limits<double>::infinity();
	const double positiveInfinity = std::numeric_limits<double>::infinity();
	for (std::size_t i = 0; i < count; ++i) {
		const SphereBody& body = snapshot[i].body;
		double lower = body.position[0], upper = body.position[0];
		if (!body.isStatic) {
			++dynamicCount;
			if (body.velocity[1] != 0.0f || body.velocity[2] != 0.0f || body.position[1] <= body.radius)
				return Result::Paused;
			const float displacement = body.velocity[0] * config.fixedStepSeconds;
			const float endpoint = body.position[0] + displacement;
			if (!std::isfinite(displacement) || !std::isfinite(endpoint) || std::fabs(displacement) > maximumDisplacement)
				return Result::Paused;
			const float endpointLow = std::nextafter(endpoint, -std::numeric_limits<float>::infinity());
			const float endpointHigh = std::nextafter(endpoint, std::numeric_limits<float>::infinity());
			const double exact = static_cast<double>(body.position[0]) + static_cast<double>(body.velocity[0]) * config.fixedStepSeconds;
			if (!std::isfinite(endpointLow) || !std::isfinite(endpointHigh) || !std::isfinite(exact)) return Result::Paused;
			const double endLow = (std::min)(static_cast<double>(endpointLow), exact);
			const double endHigh = (std::max)(static_cast<double>(endpointHigh), exact);
			if (endLow < static_cast<double>(body.position[0]) - maximumDisplacement ||
				endHigh > static_cast<double>(body.position[0]) + maximumDisplacement) return Result::Paused;
			lower = (std::min)(lower, endLow); upper = (std::max)(upper, endHigh);
		}
		low[i] = std::nextafter(lower - body.radius, negativeInfinity);
		high[i] = std::nextafter(upper + body.radius, positiveInfinity);
		if (!body.isStatic && (low[i] <= minimumX || high[i] >= maximumX)) return Result::Paused;
	}
	if (!dynamicCount) return Result::Paused;
	for (std::size_t i = 0; i < count; ++i) {
		for (std::size_t j = i + 1; j < count; ++j) {
			if (snapshot[i].body.isStatic && snapshot[j].body.isStatic) continue;
			if (low[i] <= high[j] && high[i] >= low[j]) return Result::Paused;
		}
	}
	return world.step() ? Result::Stepped : Result::StepFailed;
}

}
