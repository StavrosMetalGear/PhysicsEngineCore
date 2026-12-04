#pragma once

// Free-fly camera math for the Phase 23 Milestone M1 street demo (examples/street_demo.cpp).
// Standard library only: no Windows or OpenGL dependency, so tests/test_street_demo_camera.cpp can
// check what the demo's initial view shows without opening a window.
//
// Conventions: world is Y-up, right-handed, meters (same as the street asset). yaw = 0 and
// pitch = 0 look along -Z; positive yaw turns toward +X; positive pitch looks up. Matrices are
// column-major (OpenGL glLoadMatrixd layout). Limits: no roll, no collision for the camera, pitch
// is clamped to +/- maxPitchRadians.

#include <algorithm>
#include <array>
#include <cmath>

namespace street_demo {

using Vec3 = std::array<double, 3>;
using Matrix4 = std::array<double, 16>; // column-major

constexpr double maxPitchRadians = 1.4835298641951802; // 85 degrees
constexpr double moveSpeedMetersPerSecond = 6.0;
constexpr double turnSpeedRadiansPerSecond = 1.5;

struct Camera {
	Vec3 eye;
	double yaw; // radians
	double pitch; // radians, clamped
};

struct Projection {
	double verticalFovRadians;
	double nearPlane;
	double farPlane;
};

inline Vec3 forwardOf(const Camera& camera)
{
	const double cp = std::cos(camera.pitch);
	return {cp * std::sin(camera.yaw), std::sin(camera.pitch), -cp * std::cos(camera.yaw)};
}

inline Vec3 rightOf(const Camera& camera)
{
	return {std::cos(camera.yaw), 0.0, std::sin(camera.yaw)};
}

inline Vec3 cross(const Vec3& a, const Vec3& b)
{
	return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

inline double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

inline double clampPitch(double pitch) { return std::clamp(pitch, -maxPitchRadians, maxPitchRadians); }

// Camera at eye looking at target (target must differ from eye and not be straight up or down).
inline Camera lookAt(const Vec3& eye, const Vec3& target)
{
	const double dx = target[0] - eye[0];
	const double dy = target[1] - eye[1];
	const double dz = target[2] - eye[2];
	const double horizontal = std::sqrt(dx * dx + dz * dz);
	return {eye, std::atan2(dx, -dz), clampPitch(std::atan2(dy, horizontal))};
}

// The demo's start view: sphere A's spawn and rest positions are visible without moving.
inline Camera initialCamera() { return lookAt({0.0, 5.0, 16.0}, {0.0, 2.0, 0.0}); }

inline Projection demoProjection() { return {60.0 * 3.14159265358979323846 / 180.0, 0.1, 200.0}; }

// Inputs are -1, 0 or +1 (e.g. W minus S). Movement and turning scale with seconds, so speed does
// not depend on frame rate. Forward movement follows the view direction including pitch.
inline void moveCamera(Camera& camera, double forwardInput, double strafeInput, double upInput,
	double yawInput, double pitchInput, double seconds)
{
	camera.yaw += yawInput * turnSpeedRadiansPerSecond * seconds;
	camera.pitch = clampPitch(camera.pitch + pitchInput * turnSpeedRadiansPerSecond * seconds);
	const Vec3 forward = forwardOf(camera);
	const Vec3 right = rightOf(camera);
	const double distance = moveSpeedMetersPerSecond * seconds;
	for (std::size_t i = 0; i < 3; ++i)
		camera.eye[i] += distance * (forwardInput * forward[i] + strafeInput * right[i]);
	camera.eye[1] += distance * upInput;
}

inline Matrix4 viewMatrix(const Camera& camera)
{
	const Vec3 f = forwardOf(camera);
	const Vec3 s = rightOf(camera); // already unit length and perpendicular to f
	const Vec3 u = cross(s, f);
	return {s[0], u[0], -f[0], 0.0,
		s[1], u[1], -f[1], 0.0,
		s[2], u[2], -f[2], 0.0,
		-dot(s, camera.eye), -dot(u, camera.eye), dot(f, camera.eye), 1.0};
}

inline Matrix4 projectionMatrix(const Projection& projection, double aspect)
{
	const double f = 1.0 / std::tan(projection.verticalFovRadians / 2.0);
	const double n = projection.nearPlane;
	const double r = projection.farPlane;
	return {f / aspect, 0.0, 0.0, 0.0,
		0.0, f, 0.0, 0.0,
		0.0, 0.0, (r + n) / (n - r), -1.0,
		0.0, 0.0, 2.0 * r * n / (n - r), 0.0};
}

inline std::array<double, 4> transform(const Matrix4& m, const std::array<double, 4>& v)
{
	std::array<double, 4> out{};
	for (std::size_t row = 0; row < 4; ++row)
		out[row] = m[row] * v[0] + m[4 + row] * v[1] + m[8 + row] * v[2] + m[12 + row] * v[3];
	return out;
}

// Projects a world point. Returns false when the point is not in front of the camera (clip w <= 0);
// otherwise ndc receives normalized device coordinates (x, y, z).
inline bool worldToNdc(const Camera& camera, const Projection& projection, double aspect, const Vec3& point, Vec3& ndc)
{
	const auto eyeSpace = transform(viewMatrix(camera), {point[0], point[1], point[2], 1.0});
	const auto clip = transform(projectionMatrix(projection, aspect), eyeSpace);
	if (!(clip[3] > 0.0)) return false;
	ndc = {clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3]};
	return true;
}

}
