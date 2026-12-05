#include "examples/street_crate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

// Phase 23 Milestone M4a: the rotating-crate scene (examples/street_crate.h, used by
// examples/street_demo.cpp --crate) on the committed street asset. Runs the same reset and preset
// calls as the demo and observes only through the street_crate API and SimulationWorld getters:
// the center shot moves the crate forward with negligible spin; the off-center shot (same speed and
// direction, start point shifted sideways) spins it in the direction predicted by r x n at a visible
// rate; the mirrored offset reverses the spin; every step stays within the stability guidance; the
// per-step state hash repeats after reset (same build and machine only); the projectile bound and
// culling hold; and the quaternion-to-matrix conversion used for drawing is a proper rotation.
//
// Prediction: before contact the crate is unrotated at crateCenter, so the contact point of a shot
// whose start point is offset by (dx, dy) from the crate center lies on the +Z face at
// r = (dx, dy, h). n is the contact normal pointing into the crate (the direction of the impulse on
// the crate, here the shot direction -Z). A frictionless impulse j > 0 changes the spin by
// j I^-1 (r x n), so the predicted spin axis is r x n with its sign.

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

#ifndef STREET_SEGMENT_GLB_PATH
#error "STREET_SEGMENT_GLB_PATH must be defined by the build"
#endif

using namespace physics::experimental;
using namespace street_crate;

namespace {

constexpr double dt = 1.0 / 60.0;
constexpr std::size_t shotSteps = 180; // 3 s after the launch
constexpr double pi = 3.14159265358979323846;
constexpr double degree = pi / 180.0;
// Smallest radius or half extent involved (stability guidance, PHASE17_DESIGN.md).
constexpr double maxStepDisplacement = (projectileRadius < crateHalfExtent) ? projectileRadius : crateHalfExtent;

using Vec = std::array<double, 3>;

Vec toDouble(const std::array<float, 3>& v) { return {v[0], v[1], v[2]}; }
double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
double length(const Vec& v) { return std::sqrt(dot(v, v)); }
Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double angleBetween(const Vec& a, const Vec& b)
{
	const double c = dot(a, b) / (length(a) * length(b));
	return std::acos((std::max)(-1.0, (std::min)(1.0, c)));
}

void fnv(std::uint64_t& hash, const void* data, std::size_t size)
{
	const auto* bytes = static_cast<const unsigned char*>(data);
	for (std::size_t i = 0; i < size; ++i) {
		hash ^= bytes[i];
		hash *= 1099511628211ull;
	}
}

void fnvFloats(std::uint64_t& hash, const float* values, std::size_t count)
{
	for (std::size_t i = 0; i < count; ++i) {
		std::uint32_t bits;
		std::memcpy(&bits, &values[i], 4);
		fnv(hash, &bits, 4);
	}
}

// FNV-1a 64 over every sphere (id, position, velocity) and every crate (id, position, orientation,
// velocity, angular velocity), in copy order. Fields are hashed one by one (no struct padding).
std::uint64_t stateHash(const SimulationWorld& world)
{
	std::uint64_t hash = 14695981039346656037ull;
	std::size_t total = 0;
	world.copySpheres(nullptr, 0, total);
	std::vector<SphereSnapshot> spheres(total);
	world.copySpheres(spheres.data(), spheres.size(), total);
	for (const SphereSnapshot& s : spheres) {
		fnv(hash, &s.id, sizeof(s.id));
		fnvFloats(hash, s.body.position.data(), 3);
		fnvFloats(hash, s.body.velocity.data(), 3);
	}
	world.copyDynamicBoxes(nullptr, 0, total);
	std::vector<DynamicBoxSnapshot> crates(total);
	world.copyDynamicBoxes(crates.data(), crates.size(), total);
	for (const DynamicBoxSnapshot& c : crates) {
		fnv(hash, &c.id, sizeof(c.id));
		fnvFloats(hash, c.body.position.data(), 3);
		fnvFloats(hash, c.body.orientation.data(), 4);
		fnvFloats(hash, c.body.velocity.data(), 3);
		fnvFloats(hash, c.body.angularVelocity.data(), 3);
	}
	return hash;
}

// Per-step stability guidance: spheres |v| dt, crate corners |v| dt + |w| dt h sqrt(3).
bool stable(const CrateScene& scene, double& largest, std::string& why)
{
	std::vector<SphereSnapshot> spheres;
	if (!scene.projectiles(spheres)) {
		why = "projectiles() failed";
		return false;
	}
	for (const SphereSnapshot& s : spheres) {
		const double d = length(toDouble(s.body.velocity)) * dt;
		largest = (std::max)(largest, d);
		if (!(d <= maxStepDisplacement)) {
			why = "a projectile moved more than the smallest radius / half extent in one step";
			return false;
		}
	}
	DynamicBoxBody crate{};
	if (!scene.crate(crate)) {
		why = "crate() failed";
		return false;
	}
	const double corner = length(toDouble(crate.velocity)) * dt +
		length(toDouble(crate.angularVelocity)) * dt * crate.halfExtents[0] * std::sqrt(3.0);
	largest = (std::max)(largest, corner);
	if (!(corner <= maxStepDisplacement)) {
		why = "a crate corner moved more than the smallest radius / half extent in one step";
		return false;
	}
	return true;
}

struct ShotRun {
	std::size_t contactStep = 0; // 1-based step after the launch at which the crate first moved; 0 = never
	std::vector<DynamicBoxBody> crate; // crate[i] is the state after step i + 1
	std::vector<std::uint64_t> hashes; // hashes[i] is the state hash after step i + 1
	double largestDisplacement = 0.0;
	std::array<float, 3> launchStart{};
	std::array<float, 3> launchVelocity{};
};

enum class Preset { Center, OffCenter, Mirrored };

bool fire(CrateScene& scene, Preset preset, BodyId& id)
{
	switch (preset) {
	case Preset::Center: return scene.fireCenter(&id) == LaunchResult::Launched;
	case Preset::OffCenter: return scene.fireOffCenter(offCenterOffset, &id) == LaunchResult::Launched;
	case Preset::Mirrored: return scene.fireOffCenter(-offCenterOffset, &id) == LaunchResult::Launched;
	}
	return false;
}

// Fires the preset in the scene's current state (no reset), then steps shotSteps times.
bool runShot(CrateScene& scene, Preset preset, ShotRun& run, std::string& why)
{
	run = ShotRun{};
	BodyId id = invalidBodyId;
	if (!fire(scene, preset, id)) {
		why = "preset launch was not accepted";
		return false;
	}
	SphereBody projectile{};
	if (!scene.world().getSphere(id, projectile)) {
		why = "launched projectile missing";
		return false;
	}
	run.launchStart = projectile.position;
	run.launchVelocity = projectile.velocity;
	for (std::size_t i = 0; i < shotSteps; ++i) {
		if (!scene.step()) {
			why = "step() returned false";
			return false;
		}
		DynamicBoxBody crate{};
		if (!scene.crate(crate)) {
			why = "crate missing";
			return false;
		}
		if (run.contactStep == 0) {
			const bool moved = crate.velocity != std::array<float, 3>{0.0f, 0.0f, 0.0f} ||
				crate.angularVelocity != std::array<float, 3>{0.0f, 0.0f, 0.0f};
			if (moved) run.contactStep = i + 1;
		}
		run.crate.push_back(crate);
		run.hashes.push_back(stateHash(scene.world()));
		if (!stable(scene, run.largestDisplacement, why)) return false;
	}
	return true;
}

bool resetAndRun(CrateScene& scene, Preset preset, ShotRun& run, std::string& why)
{
	if (!scene.reset(why)) return false;
	return runShot(scene, preset, run, why);
}

std::size_t firstDifference(const std::vector<std::uint64_t>& a, const std::vector<std::uint64_t>& b)
{
	for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) if (a[i] != b[i]) return i;
	return a.size() == b.size() ? a.size() : (std::min)(a.size(), b.size());
}

// Predicted spin axis r x n (see file header) for a run's launch start point and direction.
Vec predictedAxis(const ShotRun& run)
{
	const Vec n = [&] { Vec v = toDouble(run.launchVelocity); const double l = length(v); return Vec{v[0] / l, v[1] / l, v[2] / l}; }();
	const Vec r{static_cast<double>(run.launchStart[0]) - crateCenter[0], static_cast<double>(run.launchStart[1]) - crateCenter[1],
		static_cast<double>(crateHalfExtent)};
	return cross(r, n);
}

int checkMatrix(const street_demo::Matrix4& m, const char* label)
{
	// Columns 0..2 are the images of the local axes; orthonormal with determinant +1.
	const Vec c0{m[0], m[1], m[2]}, c1{m[4], m[5], m[6]}, c2{m[8], m[9], m[10]};
	CHECK(std::fabs(dot(c0, c0) - 1.0) <= 1e-6 && std::fabs(dot(c1, c1) - 1.0) <= 1e-6 && std::fabs(dot(c2, c2) - 1.0) <= 1e-6,
		label << ": columns are unit length");
	CHECK(std::fabs(dot(c0, c1)) <= 1e-6 && std::fabs(dot(c0, c2)) <= 1e-6 && std::fabs(dot(c1, c2)) <= 1e-6,
		label << ": columns are orthogonal");
	CHECK(std::fabs(dot(cross(c0, c1), c2) - 1.0) <= 1e-6, label << ": determinant is 1");
	CHECK(m[3] == 0.0 && m[7] == 0.0 && m[11] == 0.0 && m[15] == 1.0, label << ": affine bottom row");
	return 0;
}

}

int main()
{
	// ---- Quaternion-to-matrix conversion used for drawing ----
	{
		const auto identity = poseMatrix({1.0f, 0.0f, 0.0f, 0.0f}, {1.0, 2.0, 3.0});
		const street_demo::Matrix4 expected{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1};
		CHECK(identity == expected, "identity quaternion gives the identity rotation plus translation");
		const float h = static_cast<float>(std::sqrt(0.5));
		const auto quarterY = poseMatrix({h, 0.0f, h, 0.0f}, {0.0, 0.0, 0.0});
		CHECK(std::fabs(quarterY[0]) <= 1e-6 && std::fabs(quarterY[1]) <= 1e-6 && std::fabs(quarterY[2] + 1.0) <= 1e-6,
			"90 degrees about Y maps +X to -Z");
		if (checkMatrix(quarterY, "90 degrees about Y") != 0) return 1;
		const std::array<std::array<double, 4>, 3> raw{{{0.3, -0.5, 0.7, 0.2}, {-0.9, 0.1, 0.2, -0.4}, {0.05, 0.6, -0.6, 0.5}}};
		for (const auto& q : raw) {
			const double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
			const std::array<float, 4> unit{static_cast<float>(q[0] / l), static_cast<float>(q[1] / l),
				static_cast<float>(q[2] / l), static_cast<float>(q[3] / l)};
			if (checkMatrix(poseMatrix(unit, {0.0, 0.0, 0.0}), "general unit quaternion") != 0) return 1;
		}
		// nlerp: endpoints, unit length and the shorter path.
		const std::array<float, 4> a{1.0f, 0.0f, 0.0f, 0.0f};
		const std::array<float, 4> b{h, 0.0f, h, 0.0f};
		const auto start = nlerp(a, b, 0.0);
		const auto end = nlerp(a, b, 1.0);
		const auto mid = nlerp(a, b, 0.5);
		CHECK(start[0] == 1.0 && start[1] == 0.0 && start[2] == 0.0 && start[3] == 0.0, "nlerp at 0 is the first quaternion");
		CHECK(std::fabs(end[0] - h) <= 1e-7 && std::fabs(end[2] - h) <= 1e-7, "nlerp at 1 is the second quaternion");
		CHECK(std::fabs(mid[0] * mid[0] + mid[2] * mid[2] - 1.0) <= 1e-12 && mid[1] == 0.0 && mid[3] == 0.0, "nlerp result is unit length");
		const auto flipped = nlerp(a, {-h, 0.0f, -h, 0.0f}, 0.5);
		CHECK(std::fabs(flipped[0] - mid[0]) <= 1e-12 && std::fabs(flipped[2] - mid[2]) <= 1e-12, "nlerp takes the shorter path");
		std::cout << "quaternion matrix: identity, quarter turn about Y, orthonormal/det 1 and nlerp checks passed\n";
	}

	street_asset::StreetAsset asset;
	std::string error;
	CHECK(street_asset::loadStreetAssetFile(STREET_SEGMENT_GLB_PATH, asset, error), "load street asset: " << error);
	CrateScene scene(asset);
	CHECK(scene.reset(error), "reset: " << error);
	CHECK(scene.world().configuration().gravity == (std::array<float, 3>{0.0f, 0.0f, 0.0f}), "zero-gravity world");
	CHECK(scene.world().dynamicBoxCount() == 1 && scene.lastShot() == Shot::None, "one crate, no shot after reset");
	{
		const street_demo::Vec3 forward = street_demo::forwardOf(startCamera());
		CHECK(forward[0] == 0.0 && forward[1] == 0.0 && forward[2] == -1.0, "starting camera looks exactly along -Z");
	}

	// ---- Center shot ----
	ShotRun center;
	CHECK(resetAndRun(scene, Preset::Center, center, error), "center shot: " << error);
	CHECK(scene.lastShot() == Shot::Center, "center shot label");
	CHECK(center.contactStep != 0, "center shot: the projectile contacts the crate");
	{
		const Vec shotDirection = [&] { Vec v = toDouble(center.launchVelocity); const double l = length(v); return Vec{v[0] / l, v[1] / l, v[2] / l}; }();
		double largestSpin = 0.0;
		for (std::size_t i = center.contactStep - 1; i < center.crate.size(); ++i) {
			const double spin = length(toDouble(center.crate[i].angularVelocity));
			largestSpin = (std::max)(largestSpin, spin);
			CHECK(spin <= 0.01, "center shot: |w| <= 0.01 rad/s on every step after contact (step " << i + 1 << ": " << spin << ")");
		}
		const DynamicBoxBody& last = center.crate.back();
		const Vec v = toDouble(last.velocity);
		const double speed = length(v);
		const double forward = dot(v, shotDirection);
		const Vec lateral{v[0] - forward * shotDirection[0], v[1] - forward * shotDirection[1], v[2] - forward * shotDirection[2]};
		const double angle = angleBetween(v, shotDirection);
		std::cout << "center shot: start (" << center.launchStart[0] << ", " << center.launchStart[1] << ", " << center.launchStart[2]
				  << "), first contact step " << center.contactStep << ", crate speed " << speed << " m/s, forward " << forward
				  << " m/s, lateral " << length(lateral) << " m/s, direction error " << angle / degree << " deg, largest |w| "
				  << largestSpin << " rad/s, largest step displacement " << center.largestDisplacement << " m\n";
		CHECK(speed >= 1.0, "center shot: crate speed >= 1.0 m/s");
		CHECK(angle <= 1.0 * degree, "center shot: crate velocity within 1 degree of the shot direction");
		CHECK(length(lateral) <= 0.01 * forward, "center shot: lateral speed <= 1% of forward speed");
	}

	// ---- Off-center shot and its mirror ----
	ShotRun offCenter;
	CHECK(resetAndRun(scene, Preset::OffCenter, offCenter, error), "off-center shot: " << error);
	CHECK(scene.lastShot() == Shot::OffCenter, "off-center shot label");
	ShotRun mirrored;
	CHECK(resetAndRun(scene, Preset::Mirrored, mirrored, error), "mirrored off-center shot: " << error);
	CHECK(offCenter.contactStep != 0 && mirrored.contactStep != 0, "off-center shots contact the crate");
	CHECK(offCenter.launchVelocity == center.launchVelocity && mirrored.launchVelocity == center.launchVelocity,
		"off-center shots have the same speed and direction as the center shot");
	CHECK(offCenter.launchStart[1] == center.launchStart[1] && offCenter.launchStart[2] == center.launchStart[2] &&
		offCenter.launchStart[0] != center.launchStart[0], "off-center start differs only laterally (along X)");
	{
		const Vec shotDirection = [&] { Vec v = toDouble(offCenter.launchVelocity); const double l = length(v); return Vec{v[0] / l, v[1] / l, v[2] / l}; }();
		const Vec predicted = predictedAxis(offCenter);
		const Vec predictedMirror = predictedAxis(mirrored);
		for (std::size_t i = offCenter.contactStep - 1; i < offCenter.crate.size(); ++i) {
			const double spin = length(toDouble(offCenter.crate[i].angularVelocity));
			CHECK(spin >= 1.5 && spin <= 6.0, "off-center shot: |w| in [1.5, 6] rad/s after contact (step " << i + 1 << ": " << spin << ")");
		}
		const DynamicBoxBody& last = offCenter.crate.back();
		const DynamicBoxBody& lastMirror = mirrored.crate.back();
		const Vec w = toDouble(last.angularVelocity);
		const Vec wMirror = toDouble(lastMirror.angularVelocity);
		const double spin = length(w);
		const double spinMirror = length(wMirror);
		const double axisError = angleBetween(w, predicted);
		const double axisErrorMirror = angleBetween(wMirror, predictedMirror);
		const double forward = dot(toDouble(last.velocity), shotDirection);
		const double forwardMirror = dot(toDouble(lastMirror.velocity), shotDirection);
		const double relative = std::fabs(spin - spinMirror) / spin;
		std::cout << "off-center shot (+" << offCenterOffset << " m): start (" << offCenter.launchStart[0] << ", " << offCenter.launchStart[1]
				  << ", " << offCenter.launchStart[2] << "), first contact step " << offCenter.contactStep << ", crate speed "
				  << length(toDouble(last.velocity)) << " m/s, forward " << forward << " m/s, spin " << spin << " rad/s ("
				  << spin / (2.0 * pi) << " turns/s), axis (" << w[0] / spin << ", " << w[1] / spin << ", " << w[2] / spin
				  << "), predicted r x n (" << predicted[0] << ", " << predicted[1] << ", " << predicted[2] << "), axis error "
				  << axisError / degree << " deg, largest step displacement " << offCenter.largestDisplacement << " m\n";
		std::cout << "off-center shot (-" << offCenterOffset << " m): first contact step " << mirrored.contactStep << ", crate speed "
				  << length(toDouble(lastMirror.velocity)) << " m/s, forward " << forwardMirror << " m/s, spin " << spinMirror
				  << " rad/s, axis (" << wMirror[0] / spinMirror << ", " << wMirror[1] / spinMirror << ", " << wMirror[2] / spinMirror
				  << "), axis error " << axisErrorMirror / degree << " deg, |w| relative difference to +d " << relative << "\n";
		CHECK(axisError <= 5.0 * degree, "off-center shot: spin axis within 5 degrees of r x n (same sign)");
		CHECK(dot(w, predicted) > 0.0, "off-center shot: spin sign matches r x n");
		CHECK(axisErrorMirror <= 5.0 * degree && dot(wMirror, predictedMirror) > 0.0, "mirrored shot: spin axis and sign match r x n");
		CHECK(dot(w, wMirror) < 0.0, "mirroring the offset reverses the spin");
		CHECK(relative <= 1e-3, "mirrored spin magnitude within 1e-3 relative");
		CHECK(forward > 0.0 && forwardMirror > 0.0, "off-center shots: forward crate velocity component is positive");
	}

	// ---- Repeatability (same build and machine only) ----
	for (const Preset preset : {Preset::Center, Preset::OffCenter}) {
		const char* name = preset == Preset::Center ? "center" : "off-center";
		const ShotRun& first = preset == Preset::Center ? center : offCenter;
		ShotRun repeat;
		CHECK(resetAndRun(scene, preset, repeat, error), name << " repeat: " << error);
		CHECK(firstDifference(first.hashes, repeat.hashes) == first.hashes.size(), name << ": repeat after reset is identical");
		// Other shots first (the other preset, then a free launch), then reset and the preset again.
		ShotRun other;
		CHECK(resetAndRun(scene, preset == Preset::Center ? Preset::OffCenter : Preset::Center, other, error), name << " other shot: " << error);
		CHECK(scene.launch(street_demo::lookAt({0.0, 5.0, 12.0}, {-3.0, 4.0, 0.0})) == LaunchResult::Launched, name << ": free launch");
		for (int i = 0; i < 60; ++i) CHECK(scene.step(), name << ": step after free launch");
		CHECK(scene.lastShot() == Shot::Free, "free shot label");
		ShotRun afterOthers;
		CHECK(resetAndRun(scene, preset, afterOthers, error), name << " after other shots: " << error);
		CHECK(firstDifference(first.hashes, afterOthers.hashes) == first.hashes.size(), name << ": reset after other shots is identical");
		// Reset, 300 idle steps, then the preset.
		CHECK(scene.reset(error), name << " reset: " << error);
		for (int i = 0; i < 300; ++i) CHECK(scene.step(), name << ": idle step");
		ShotRun afterIdle;
		CHECK(runShot(scene, preset, afterIdle, error), name << " after idle steps: " << error);
		CHECK(firstDifference(first.hashes, afterIdle.hashes) == first.hashes.size(), name << ": reset + 300 idle steps is identical");
		std::cout << name << " repeatability: " << first.hashes.size() << " per-step hashes identical for first run, repeat, "
				  << "reset after other shots, and reset + 300 idle steps (final hash 0x" << std::hex << first.hashes.back() << std::dec << ")\n";
	}

	// ---- Projectile bound and culling ----
	{
		CHECK(scene.reset(error), "bound reset: " << error);
		const street_demo::Camera away = street_demo::lookAt({0.0, 5.0, 20.0}, {0.0, 5.0, 40.0}); // looks along +Z, away from everything
		for (std::size_t shot = 0; shot < maxProjectiles + 2; ++shot) {
			CHECK(scene.launch(away) == LaunchResult::Launched, "bound: launch " << shot);
			for (int i = 0; i < 10; ++i) CHECK(scene.step(), "bound: step");
		}
		std::vector<SphereSnapshot> spheres;
		CHECK(scene.projectiles(spheres) && spheres.size() == maxProjectiles && scene.projectileIds().size() == maxProjectiles,
			"at most maxProjectiles projectiles exist (oldest removed first)");
		CHECK(spheres.front().id == scene.projectileIds().front(), "projectile order is insertion order");
		for (int i = 0; i < 600; ++i) CHECK(scene.step(), "cull: step");
		CHECK(scene.projectiles(spheres) && spheres.empty() && scene.projectileIds().empty(), "projectiles beyond cullDistance are removed");
		CHECK(scene.world().dynamicBoxCount() == 1, "the crate is never culled");
		CHECK(scene.fireCenter() == LaunchResult::Launched, "launch after culling");
		CHECK(scene.fireCenter() == LaunchResult::Blocked, "a launch overlapping the previous projectile is blocked");
	}

	std::cout << "test_street_crate passed\n";
	return 0;
}
