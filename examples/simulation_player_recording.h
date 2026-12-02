#pragma once

#include "simulation_replay_file.h"

#include <cstring>
#include <utility>

namespace simulation_player {

class Recording {
public:
	static constexpr std::size_t eventLimit = 2000;

	explicit Recording(const physics::experimental::WorldConfiguration& configuration)
	{
		log_.configuration = configuration;
		log_.events.reserve(eventLimit);
		frames_.reserve(eventLimit);
	}

	bool room(std::size_t events) const { return events <= eventLimit - log_.events.size(); }
	bool good() const { return good_; }
	std::size_t size() const { return log_.events.size(); }

	static void observe(void* context, const simulation_replay::Event& event,
		const physics::experimental::SimulationWorld& world)
	{
		static_cast<Recording*>(context)->append(event, world);
	}

	void append(const simulation_replay::Event& event, const physics::experimental::SimulationWorld& world)
	{
		if (!good_ || !room(1)) { good_ = false; return; }
		simulation_replay::Frame frame;
		frame.tick = world.stepCount();
		frame.bodies.resize(world.bodyCount());
		std::size_t count = 0;
		if (!world.copySpheres(frame.bodies.data(), frame.bodies.size(), count) || count != frame.bodies.size()) {
			good_ = false; return;
		}
		log_.events.push_back(event);
		frames_.push_back(std::move(frame));
	}

	bool save(const std::filesystem::path& path, std::string& error) const
	{
		if (!good_) { error = "Recording is incomplete"; return false; }
		std::string expected, actual;
		if (!simulation_replay::write(log_, expected)) { error = "Recording validation failed"; return false; }
		if (!simulation_replay::writeNewFile(path, log_, error)) return false;
		simulation_replay::Log decoded;
		std::vector<simulation_replay::Frame> frames;
		if (!simulation_replay::readFile(path, decoded, error) || !simulation_replay::write(decoded, actual) ||
			expected != actual || !simulation_replay::replay(decoded, frames) || frames.size() != frames_.size()) {
			error = "Replay readback or event verification failed"; return false;
		}
		for (std::size_t i = 0; i < frames.size(); ++i) {
			if (!sameFrame(frames[i], frames_[i])) { error = "Replay snapshot mismatch"; return false; }
		}
		return true;
	}

private:
	static bool sameFloat(float a, float b) { return std::memcmp(&a, &b, sizeof(a)) == 0; }
	static bool sameFrame(const simulation_replay::Frame& a, const simulation_replay::Frame& b)
	{
		if (a.tick != b.tick || a.bodies.size() != b.bodies.size()) return false;
		for (std::size_t i = 0; i < a.bodies.size(); ++i) {
			const auto& x = a.bodies[i]; const auto& y = b.bodies[i];
			if (x.id != y.id || x.body.isStatic != y.body.isStatic ||
				!sameFloat(x.body.radius, y.body.radius) || !sameFloat(x.body.mass, y.body.mass)) return false;
			for (std::size_t j = 0; j < 3; ++j)
				if (!sameFloat(x.body.position[j], y.body.position[j]) || !sameFloat(x.body.velocity[j], y.body.velocity[j])) return false;
		}
		return true;
	}

	simulation_replay::Log log_;
	std::vector<simulation_replay::Frame> frames_;
	bool good_ = true;
};

}
