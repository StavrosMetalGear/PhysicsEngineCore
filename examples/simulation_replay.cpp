#include "simulation_replay.h"
#include "simulation_multi_chunk_guard.h"

#include <charconv>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>
#include <utility>

namespace simulation_replay {
namespace {

bool validConfig(const WorldConfiguration& c)
{
	// Versions 1 and 2 have no sleep fields, so a sleeping-enabled world cannot be represented.
	if (c.sleep.enabled) return false;
	// Nor do they record the contact filter; a broadphase-enabled configuration is rejected rather
	// than silently decoded as brute force.
	if (c.broadphase.enabled) return false;
	// Nor do they record the floor setting; a floor-disabled configuration is rejected and decoded
	// logs always have the default Y=0 floor enabled.
	if (!c.floor.enabled) return false;
	if (c.capacity > maxBodies || !std::isfinite(c.fixedStepSeconds) || c.fixedStepSeconds <= 0.0f ||
		c.contactIterations == 0 || c.contactIterations > 32 || !std::isfinite(c.restitution) ||
		c.restitution < 0.0f || c.restitution > 1.0f || !std::isfinite(c.bounceThreshold) || c.bounceThreshold < 0.0f) return false;
	for (float x : c.gravity) if (!std::isfinite(x)) return false;
	return true;
}

bool finite(const std::array<float, 3>& values)
{
	for (float value : values) if (!std::isfinite(value)) return false;
	return true;
}

bool validEvent(const Event& e)
{
	switch (e.action) {
	case Action::Add:
		return finite(e.body.position) && finite(e.body.velocity) && std::isfinite(e.body.radius) &&
			std::isfinite(e.body.mass);
	case Action::Remove: case Action::Step: return true;
	case Action::Velocity: return finite(e.vector);
	case Action::Guard:
		return finite(e.vector) && (e.guardOutcome == GuardOutcome::Paused || e.guardOutcome == GuardOutcome::Stepped ||
			e.guardOutcome == GuardOutcome::StepFailed);
	}
	return false;
}

bool run(const Log& log, std::vector<Frame>& frames)
{
	if (!std::numeric_limits<float>::is_iec559 || sizeof(float) != sizeof(std::uint32_t) ||
		!validConfig(log.configuration) || (log.version != 1 && log.version != 2) || log.events.size() > maxEvents) return false;
	const auto& c = log.configuration;
	if (c.capacity != 0 && log.events.size() > 1000000 / c.capacity) return false;
	SimulationWorld world(c.capacity, c.fixedStepSeconds, c.gravity, c.contactIterations, c.restitution, c.bounceThreshold);
	std::vector<Frame> result;
	result.reserve(log.events.size());
	for (const Event& e : log.events) {
		if (!validEvent(e) || e.tick != world.stepCount()) return false;
		bool success = false;
		switch (e.action) {
		case Action::Add: {
			const BodyId id = world.addSphere(e.body);
			if (id != e.id) return false;
			break;
		}
		case Action::Remove: success = world.removeSphere(e.id); if (success != e.success) return false; break;
		case Action::Velocity: success = world.setSphereVelocity(e.id, e.vector); if (success != e.success) return false; break;
		case Action::Step: success = world.step(); if (success != e.success) return false; break;
		case Action::Guard: {
			if (log.version != 2) return false;
			simulation_chunks::Chunk chunk{}; chunk.owner = &world; chunk.ids = e.chunkIds;
			const auto result = simulation_multi_chunk_guard::guardedStep(world, chunk, e.vector[0], e.vector[1], e.vector[2]);
			const auto expected = e.guardOutcome == GuardOutcome::Paused ? simulation_multi_chunk_guard::Result::Paused :
				(e.guardOutcome == GuardOutcome::Stepped ? simulation_multi_chunk_guard::Result::Stepped : simulation_multi_chunk_guard::Result::StepFailed);
			if (result != expected) return false;
			break;
		}
		}
		Frame frame;
		frame.tick = world.stepCount();
		frame.bodies.resize(world.bodyCount());
		std::size_t count = 0;
		if (!world.copySpheres(frame.bodies.data(), frame.bodies.size(), count) || count != frame.bodies.size()) return false;
		result.push_back(std::move(frame));
	}
	frames = std::move(result);
	return true;
}

void putFloat(std::ostream& out, float value)
{
	std::uint32_t bits = 0;
	std::memcpy(&bits, &value, sizeof(bits));
	out << std::hex << std::setfill('0') << std::setw(8) << bits << std::dec;
}

bool token(std::istream& in, std::string& value)
{
	return static_cast<bool>(in >> value);
}

template <class T>
bool number(std::istream& in, T& value)
{
	std::string text;
	if (!token(in, text) || text.empty()) return false;
	T parsed{};
	const auto r = std::from_chars(text.data(), text.data() + text.size(), parsed, 10);
	if (r.ec != std::errc{} || r.ptr != text.data() + text.size()) return false;
	value = parsed;
	return true;
}

bool boolean(std::istream& in, bool& value)
{
	std::string text;
	if (!token(in, text) || (text != "0" && text != "1")) return false;
	value = text == "1";
	return true;
}

bool getFloat(std::istream& in, float& value)
{
	std::string text;
	if (!token(in, text) || text.size() != 8) return false;
	std::uint32_t bits = 0;
	const auto r = std::from_chars(text.data(), text.data() + text.size(), bits, 16);
	if (r.ec != std::errc{} || r.ptr != text.data() + text.size()) return false;
	std::memcpy(&value, &bits, sizeof(value));
	return std::isfinite(value);
}

bool vector(std::istream& in, std::array<float, 3>& values)
{
	for (float& value : values) if (!getFloat(in, value)) return false;
	return true;
}

void putVector(std::ostream& out, const std::array<float, 3>& values)
{
	for (float value : values) { out << ' '; putFloat(out, value); }
}

}

bool replay(const Log& log, std::vector<Frame>& output)
{
	return run(log, output);
}

bool write(const Log& log, std::string& output)
{
	std::vector<Frame> frames;
	if (!run(log, frames)) return false;
	std::ostringstream out;
	out.imbue(std::locale::classic());
	const auto& c = log.configuration;
	out << "PEC_REPLAY " << log.version << "\nCONFIG " << c.capacity << ' '; putFloat(out, c.fixedStepSeconds);
	putVector(out, c.gravity);
	out << ' ' << c.contactIterations << ' '; putFloat(out, c.restitution); out << ' '; putFloat(out, c.bounceThreshold);
	out << "\nEVENTS " << log.events.size() << '\n';
	for (const Event& e : log.events) {
		switch (e.action) {
		case Action::Add:
			out << "ADD " << e.tick << ' ' << e.id; putVector(out, e.body.position); putVector(out, e.body.velocity);
			out << ' '; putFloat(out, e.body.radius); out << ' ' << e.body.isStatic << ' '; putFloat(out, e.body.mass); break;
		case Action::Remove: out << "REMOVE " << e.tick << ' ' << e.id << ' ' << e.success; break;
		case Action::Velocity: out << "VELOCITY " << e.tick << ' ' << e.id; putVector(out, e.vector); out << ' ' << e.success; break;
		case Action::Step: out << "STEP " << e.tick << ' ' << e.success; break;
		case Action::Guard:
			out << "GUARD " << e.tick << ' ' << e.chunkIds[0] << ' ' << e.chunkIds[1];
			putVector(out, e.vector); out << ' ' << static_cast<unsigned int>(e.guardOutcome); break;
		}
		out << '\n';
		if (!out || out.tellp() > static_cast<std::streamoff>(maxBytes)) return false;
	}
	std::string result = out.str();
	if (result.size() > maxBytes) return false;
	output = std::move(result);
	return true;
}

bool read(const std::string& input, Log& output)
{
	if (input.size() > maxBytes || !std::numeric_limits<float>::is_iec559 || sizeof(float) != sizeof(std::uint32_t)) return false;
	std::istringstream in(input);
	in.imbue(std::locale::classic());
	std::string name;
	unsigned int version = 0;
	Log result;
	auto& c = result.configuration;
	std::size_t count = 0;
	if (!token(in, name) || name != "PEC_REPLAY" || !number(in, version) || (version != 1 && version != 2) ||
		!token(in, name) || name != "CONFIG" || !number(in, c.capacity) || !getFloat(in, c.fixedStepSeconds) ||
		!vector(in, c.gravity) || !number(in, c.contactIterations) || !getFloat(in, c.restitution) ||
		!getFloat(in, c.bounceThreshold) || !validConfig(c) || !token(in, name) || name != "EVENTS" ||
		!number(in, count) || count > maxEvents) return false;
	result.version = version;
	result.events.reserve(count);
	for (std::size_t i = 0; i < count; ++i) {
		Event e;
		if (!token(in, name) || !number(in, e.tick)) return false;
		if (name == "ADD") {
			e.action = Action::Add;
			if (!number(in, e.id) || !vector(in, e.body.position) || !vector(in, e.body.velocity) ||
				!getFloat(in, e.body.radius) || !boolean(in, e.body.isStatic) || !getFloat(in, e.body.mass)) return false;
		} else if (name == "REMOVE") {
			e.action = Action::Remove;
			if (!number(in, e.id) || !boolean(in, e.success)) return false;
		} else if (name == "VELOCITY") {
			e.action = Action::Velocity;
			if (!number(in, e.id) || !vector(in, e.vector) || !boolean(in, e.success)) return false;
		} else if (name == "STEP") {
			e.action = Action::Step;
			if (!boolean(in, e.success)) return false;
		} else if (name == "GUARD" && version == 2) {
			e.action = Action::Guard;
			unsigned int outcome = 0;
			if (!number(in, e.chunkIds[0]) || !number(in, e.chunkIds[1]) || !vector(in, e.vector) ||
				!number(in, outcome) || outcome > 2) return false;
			e.guardOutcome = static_cast<GuardOutcome>(outcome);
		} else return false;
		result.events.push_back(e);
	}
	if (token(in, name)) return false;
	std::vector<Frame> frames;
	if (!run(result, frames)) return false;
	output = std::move(result);
	return true;
}

}
