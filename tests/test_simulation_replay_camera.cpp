#include "examples/simulation_replay_camera.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace simulation_replay;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	ReplayCamera camera;
	Frame empty;
	CHECK(!camera.frame(nullptr, 1.0) && !camera.frame(&empty, 1.0) && camera.distance() == 19.0, "empty frame leaves camera unchanged");
	Frame frame;
	SphereSnapshot first{}; first.body = {{1000000.0f, 20.0f, -3000000.0f}, {}, 2.0f};
	SphereSnapshot second{}; second.body = {{1000010.0f, 24.0f, -3000000.0f}, {}, 1.0f, true};
	frame.bodies = {first, second};
	CHECK(!camera.frame(&frame, 0.0) && camera.frame(&frame, 1.0), "frame finite scene");
	CHECK(camera.center()[0] == 1000004.5 && camera.center()[1] == 21.5 && camera.center()[2] == -3000000.0,
		"frame center includes sphere radii");
	const double wide = camera.distance();
	CHECK(camera.frame(&frame, 0.25) && camera.distance() > wide, "portrait framing increases distance");
	const auto initial = camera.center();
	camera.pan(0.1, 0.1); CHECK(camera.center() != initial, "pan changes center");
	camera.orbit(10000.0, 10000.0); CHECK(camera.pitch() == 89.0 && std::abs(camera.yaw()) <= 180.0, "orbit bounded");
	camera.zoom(0.5); CHECK(camera.distance() > 0.0, "zoom remains positive");
	const auto before = camera.center(); const double distance = camera.distance();
	camera.pan(std::numeric_limits<double>::infinity(), 0.0); camera.zoom(0.0);
	CHECK(camera.center() == before && camera.distance() == distance, "invalid navigation ignored");
	frame.bodies[0].body.position[0] = std::numeric_limits<float>::max();
	frame.bodies[1].body.position[0] = -std::numeric_limits<float>::max();
	CHECK(camera.frame(&frame, 1.0) && std::isfinite(camera.distance()) && camera.distance() > 1e38,
		"extreme finite positions framed without float overflow");
	const auto extremeCenter = camera.center(); const double extremeDistance = camera.distance();
	CHECK(!camera.frame(&frame, std::numeric_limits<double>::denorm_min()) &&
		camera.center() == extremeCenter && camera.distance() == extremeDistance, "unrepresentable framing preserves state");
	camera.orbit(std::numeric_limits<double>::max(), 0.0);
	CHECK(std::isfinite(camera.yaw()), "extreme finite orbit remains finite");
	std::cout << "Replay camera checks passed.\n";
	return 0;
}
