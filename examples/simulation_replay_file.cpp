#include "simulation_replay_file.h"

#include <cstdio>
#include <fstream>
#include <utility>

namespace simulation_replay {

bool writeNewFile(const std::filesystem::path& path, const Log& log, std::string& error)
{
	std::string bytes;
	if (!write(log, bytes)) { error = "Invalid replay log"; return false; }
#ifdef _WIN32
	std::FILE* file = nullptr;
	if (_wfopen_s(&file, path.c_str(), L"wbx") != 0) file = nullptr;
#else
	std::FILE* file = std::fopen(path.c_str(), "wbx");
#endif
	if (!file) { error = "Cannot exclusively create replay file"; return false; }
	const bool wrote = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
	const bool closed = std::fclose(file) == 0;
	if (!wrote || !closed) { error = "Replay write or close failed; partial file may remain"; return false; }
	error.clear();
	return true;
}

bool readFile(const std::filesystem::path& path, Log& output, std::string& error)
{
	std::ifstream input(path, std::ios::binary);
	if (!input) { error = "Cannot open replay file"; return false; }
	std::string bytes(maxBytes + 1, '\0');
	input.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
	const std::streamsize count = input.gcount();
	if (input.bad() || (input.fail() && !input.eof())) { error = "Replay read failed"; return false; }
	if (count > static_cast<std::streamsize>(maxBytes)) { error = "Replay file exceeds size limit"; return false; }
	bytes.resize(static_cast<std::size_t>(count));
	Log parsed;
	if (!read(bytes, parsed)) { error = "Invalid replay file"; return false; }
	output = std::move(parsed);
	error.clear();
	return true;
}

}
