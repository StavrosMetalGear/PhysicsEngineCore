#pragma once

#include "simulation_replay.h"

#include <filesystem>

namespace simulation_replay {

bool writeNewFile(const std::filesystem::path& path, const Log& log, std::string& error);
bool readFile(const std::filesystem::path& path, Log& output, std::string& error);

}
