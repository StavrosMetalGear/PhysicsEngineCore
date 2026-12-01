#pragma once

#include "simulation_replay.h"

#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <utility>

namespace simulation_replay {

struct GuardDetails {
	std::string outcome;
	std::string chunkIds;
	std::string interval;
	std::string displacement;
};

inline bool inspectGuard(const Event* event, GuardDetails& output)
{
	if (!event || event->action != Action::Guard) return false;
	GuardDetails result;
	switch (event->guardOutcome) {
	case GuardOutcome::Paused: result.outcome = "GUARD PAUSED"; break;
	case GuardOutcome::Stepped: result.outcome = "GUARD STEPPED"; break;
	case GuardOutcome::StepFailed: result.outcome = "GUARD STEP FAILED"; break;
	default: return false;
	}
	result.chunkIds = "Chunk IDs: " + std::to_string(event->chunkIds[0]) + ", " + std::to_string(event->chunkIds[1]);
	std::ostringstream out;
	out.imbue(std::locale::classic()); out << std::setprecision(std::numeric_limits<float>::max_digits10);
	out << "Host-declared X interval: [" << event->vector[0] << ", " << event->vector[1] << ']';
	result.interval = out.str();
	out.str(""); out.clear();
	out << "Max displacement: " << event->vector[2];
	result.displacement = out.str();
	output = std::move(result);
	return true;
}

}
