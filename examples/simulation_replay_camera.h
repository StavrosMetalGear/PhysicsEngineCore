#pragma once

#include "simulation_replay.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace simulation_replay {

class ReplayCamera {
public:
	bool frame(const Frame* frame, double aspect)
	{
		if (!frame || frame->bodies.empty() || !std::isfinite(aspect) || aspect <= 0.0) return false;
		std::array<double, 3> low{}, high{};
		for (std::size_t i = 0; i < frame->bodies.size(); ++i) {
			const auto& body = frame->bodies[i].body;
			for (std::size_t axis = 0; axis < 3; ++axis) {
				const double center = body.position[axis];
				const double radius = body.radius;
				if (i == 0) { low[axis] = center - radius; high[axis] = center + radius; }
				else { low[axis] = (std::min)(low[axis], center - radius); high[axis] = (std::max)(high[axis], center + radius); }
			}
		}
		double extent = 0.0;
		std::array<double, 3> center{};
		for (std::size_t axis = 0; axis < 3; ++axis) {
			center[axis] = low[axis] + (high[axis] - low[axis]) * 0.5;
			extent = (std::max)(extent, (high[axis] - low[axis]) * 0.5);
		}
		const double radius = (std::max)(extent * std::sqrt(3.0), 0.001);
		const double halfAngle = std::atan((std::min)(1.0, aspect) * (2.0 / 3.0));
		const double distance = radius * 1.25 / std::sin(halfAngle);
		if (!std::isfinite(distance) || distance < 1e-5 || distance > 1e42) return false;
		center_ = center;
		distance_ = distance;
		return true;
	}
	void orbit(double yaw, double pitch)
	{
		if (!std::isfinite(yaw) || !std::isfinite(pitch)) return;
		yaw_ = std::remainder(yaw_ + std::remainder(yaw, 360.0), 360.0);
		pitch_ = (std::max)(-89.0, (std::min)(89.0, pitch_ + pitch));
	}
	void zoom(double factor)
	{
		if (!std::isfinite(factor) || factor <= 0.0) return;
		distance_ = (std::max)(1e-5, (std::min)(1e42, distance_ * factor));
	}
	void pan(double x, double y)
	{
		if (!std::isfinite(x) || !std::isfinite(y)) return;
		constexpr double pi = 3.14159265358979323846;
		const double yaw = yaw_ * pi / 180.0, pitch = pitch_ * pi / 180.0;
		const double dx = x * distance_, dy = y * distance_;
		std::array<double, 3> next = {
			center_[0] + dx * std::cos(yaw) - dy * std::sin(yaw) * std::sin(pitch),
			center_[1] + dy * std::cos(pitch),
			center_[2] + dx * std::sin(yaw) + dy * std::cos(yaw) * std::sin(pitch)};
		for (double value : next) if (!std::isfinite(value) || std::abs(value) > 1e42) return;
		center_ = next;
	}
	const std::array<double, 3>& center() const { return center_; }
	double distance() const { return distance_; }
	double yaw() const { return yaw_; }
	double pitch() const { return pitch_; }
private:
	std::array<double, 3> center_{};
	double distance_ = 19.0;
	double yaw_ = -35.0;
	double pitch_ = 28.0;
};

}
