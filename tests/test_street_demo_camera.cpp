#include "examples/street_demo_camera.h"

#include <cmath>
#include <iostream>

// Phase 23 Milestone M1: the street demo's initial camera (examples/street_demo_camera.h, used by
// examples/street_demo.cpp) shows sphere A's spawn and rest positions, sphere B's spawn and the
// road top without the user moving the camera. Geometry from scripts/ralph/prd.json sharedGeometry.
// This checks projection math only; it does not open a window or prove what a person sees.

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

using namespace street_demo;

namespace {

constexpr double radius = 0.5;
constexpr double limit = 0.95;

struct NamedPoint {
	const char* name;
	Vec3 point;
};

const NamedPoint points[] = {
	{"sphere A spawn top", {0.0, 6.0 + radius, 0.0}},
	{"sphere A spawn bottom", {0.0, 6.0 - radius, 0.0}},
	{"sphere A rest top", {0.0, 1.5 + radius, 0.0}},
	{"sphere A rest bottom", {0.0, 1.5 - radius, 0.0}},
	{"sphere B spawn center", {0.0, 6.0, 6.0}},
	{"road top center", {0.0, 1.0, 0.0}},
};

bool near(double a, double b, double tolerance = 1e-9) { return std::fabs(a - b) <= tolerance; }

}

int main()
{
	const Camera camera = initialCamera();
	const Projection projection = demoProjection();
	CHECK(near(camera.eye[0], 0.0) && near(camera.eye[1], 5.0) && near(camera.eye[2], 16.0), "initial eye is (0, 5, 16)");

	for (const double aspect : {16.0 / 9.0, 4.0 / 3.0}) {
		for (const NamedPoint& entry : points) {
			Vec3 ndc{};
			CHECK(worldToNdc(camera, projection, aspect, entry.point, ndc), entry.name << " is in front of the camera (aspect " << aspect << ")");
			std::cout << "aspect " << aspect << ' ' << entry.name << " ndc (" << ndc[0] << ", " << ndc[1] << ", " << ndc[2] << ")\n";
			CHECK(std::fabs(ndc[0]) <= limit && std::fabs(ndc[1]) <= limit, entry.name << " is inside NDC [-0.95, 0.95] (aspect " << aspect << ")");
			CHECK(ndc[2] >= -1.0 && ndc[2] <= 1.0, entry.name << " is between the near and far planes");
		}
	}

	// The look-at target projects to the screen center.
	Vec3 center{};
	CHECK(worldToNdc(camera, projection, 16.0 / 9.0, {0.0, 2.0, 0.0}, center) && near(center[0], 0.0, 1e-9) && near(center[1], 0.0, 1e-9),
		"look-at target projects to the screen center");

	// A point behind the camera is rejected.
	Vec3 behind{};
	CHECK(!worldToNdc(camera, projection, 16.0 / 9.0, {0.0, 5.0, 30.0}, behind), "point behind the camera is rejected");

	// Movement scales with time (frame-rate independent) and pitch is clamped.
	Camera a = initialCamera();
	Camera b = initialCamera();
	moveCamera(a, 1.0, 0.0, 0.0, 0.0, 0.0, 0.5);
	for (int i = 0; i < 50; ++i) moveCamera(b, 1.0, 0.0, 0.0, 0.0, 0.0, 0.01);
	for (std::size_t i = 0; i < 3; ++i) CHECK(near(a.eye[i], b.eye[i], 1e-9), "movement depends on elapsed time, not frame count");
	const double moved = std::sqrt(std::pow(a.eye[0] - camera.eye[0], 2) + std::pow(a.eye[1] - camera.eye[1], 2) + std::pow(a.eye[2] - camera.eye[2], 2));
	CHECK(near(moved, moveSpeedMetersPerSecond * 0.5, 1e-9), "forward speed is moveSpeedMetersPerSecond");
	Camera up = initialCamera();
	moveCamera(up, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0);
	CHECK(near(up.eye[1], camera.eye[1] + moveSpeedMetersPerSecond) && near(up.eye[0], 0.0) && near(up.eye[2], 16.0), "Page Up moves straight up");
	Camera tilt = initialCamera();
	moveCamera(tilt, 0.0, 0.0, 0.0, 0.0, 1.0, 100.0);
	CHECK(near(tilt.pitch, maxPitchRadians), "pitch is clamped upward");
	moveCamera(tilt, 0.0, 0.0, 0.0, 0.0, -1.0, 100.0);
	CHECK(near(tilt.pitch, -maxPitchRadians), "pitch is clamped downward");
	Camera strafe = initialCamera();
	moveCamera(strafe, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0);
	CHECK(near(strafe.eye[0], moveSpeedMetersPerSecond) && near(strafe.eye[1], 5.0) && near(strafe.eye[2], 16.0), "D strafes along +X at yaw 0");

	std::cout << "test_street_demo_camera passed\n";
	return 0;
}
