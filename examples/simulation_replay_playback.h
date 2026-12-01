#pragma once

#include "simulation_replay.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace simulation_replay {

class Playback {
public:
	bool load(const Log& log)
	{
		std::vector<Frame> frames;
		if (!replay(log, frames)) return false;
		Log copied = log;
		log_ = std::move(copied);
		frames_ = std::move(frames);
		restart();
		return true;
	}
	void restart() { position_ = 0; paused_ = true; elapsed_ = 0.0; }
	bool step()
	{
		paused_ = true;
		elapsed_ = 0.0;
		if (position_ == frames_.size()) return false;
		++position_;
		return true;
	}
	void setPaused(bool paused) { paused_ = paused || position_ == frames_.size(); elapsed_ = 0.0; }
	bool paused() const { return paused_; }
	bool setSpeed(double speed)
	{
		if (!std::isfinite(speed) || speed < 0.25 || speed > 8.0) return false;
		speed_ = speed;
		elapsed_ = 0.0;
		return true;
	}
	double speed() const { return speed_; }
	void advance(double seconds)
	{
		if (paused_ || !std::isfinite(seconds) || seconds < 0.0) return;
		elapsed_ += (std::min)(seconds, 1.0) * speed_;
		if (elapsed_ >= 0.5 && position_ < frames_.size()) {
			elapsed_ = (std::min)(elapsed_ - 0.5, 0.5);
			++position_;
			const Event& current = log_.events[position_ - 1];
			const bool pause = current.action == Action::Guard ? current.guardOutcome != GuardOutcome::Stepped :
				(current.action == Action::Add ? current.id == invalidBodyId : !current.success);
			if (pause) { paused_ = true; elapsed_ = 0.0; }
		}
		if (position_ == frames_.size()) { paused_ = true; elapsed_ = 0.0; }
	}
	std::size_t position() const { return position_; }
	std::size_t count() const { return frames_.size(); }
	const Frame* frame() const { return position_ ? &frames_[position_ - 1] : nullptr; }
	const Event* event() const { return position_ ? &log_.events[position_ - 1] : nullptr; }

private:
	Log log_;
	std::vector<Frame> frames_;
	std::size_t position_ = 0;
	bool paused_ = true;
	double speed_ = 1.0;
	double elapsed_ = 0.0;
};

}
