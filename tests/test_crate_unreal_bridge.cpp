#include "examples/crate_unreal_bridge.h"
#include "examples/street_crate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

// Milestone M5a: the Unreal-independent crate bridge (examples/crate_unreal_bridge.h).
// (a) every literal anchor of the conversion, written here as literals (never taken from the bridge);
// (b) 200 deterministic pseudo-random rotations and vectors: rotating M v with the converted
//     quaternion equals M (R v), the converted rotation is orthonormal with determinant +1, and
//     positions map to 100 M p;
// (c) mutation sensitivity: deliberately wrong conversions written in this test (scale 1; quaternion
//     copied as (x, y, z, w) without the sign change) fail checks (a) and (b);
// (d) the bridge's PEC crate and projectile states are bitwise identical to a directly driven
//     street_crate::CrateScene for the center, +0.2 m and -0.2 m shots over 180 steps;
// (e) interpolation: exactly the converted previous step at alpha 0 and the current step at alpha 1,
//     unit-length orientation in between;
// (f) a missing GLB path fails with a message, every call on a null session returns false, and every
//     header function is noexcept.

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

#ifndef STREET_SEGMENT_GLB_PATH
#error "STREET_SEGMENT_GLB_PATH must be defined by the build"
#endif

namespace b = crate_unreal_bridge;

namespace {

using b::Vector3;

constexpr double tolerance = 1e-12;
constexpr double sin45 = 0.70710678118654752440;
constexpr std::size_t shotSteps = 180;

// ---- Conversions under test, as function pointers so the mutants can be swapped in ----
struct Conversion {
	Vector3 (*location)(const Vector3&);
	b::UnrealQuaternion (*rotation)(const b::PecQuaternion&);
	Vector3 (*angular)(const Vector3&);
};

Vector3 bridgeLocation(const Vector3& p) { return b::toUnrealLocationCm(p); }
b::UnrealQuaternion bridgeRotation(const b::PecQuaternion& q) { return b::toUnrealRotation(q); }
Vector3 bridgeAngular(const Vector3& w) { return b::toUnrealAngularVelocity(w); }

// Mutant 1: forgets the metre-to-centimetre scale.
Vector3 wrongScaleLocation(const Vector3& p) { return {-p.z, p.x, p.y}; }
// Mutant 2: copies the PEC quaternion components into FQuat order without the axis map and signs.
b::UnrealQuaternion wrongRotation(const b::PecQuaternion& q) { return {q.x, q.y, q.z, q.w}; }

// ---- Independent reference math (test-owned) ----
using Mat3 = std::array<std::array<double, 3>, 3>;
const Mat3 M{{{0.0, 0.0, -1.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}}};

Vector3 mul(const Mat3& m, const Vector3& v)
{
	return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
		m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
}

// Rotation matrix of a unit quaternion with scalar w and vector (x, y, z) (Hamilton convention, the
// one FQuat::RotateVector and SimulationWorld use).
Mat3 rotationMatrix(double w, double x, double y, double z)
{
	return {{{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
		{2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
		{2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}}};
}
Mat3 pecMatrix(const b::PecQuaternion& q) { return rotationMatrix(q.w, q.x, q.y, q.z); }
Mat3 ueMatrix(const b::UnrealQuaternion& q) { return rotationMatrix(q.w, q.x, q.y, q.z); }

bool near(double a, double b, double tol = tolerance) { return std::fabs(a - b) <= tol * (std::max)(1.0, std::fabs(b)); }
bool near(const Vector3& a, const Vector3& b, double tol = tolerance) { return near(a.x, b.x, tol) && near(a.y, b.y, tol) && near(a.z, b.z, tol); }
bool same(const Vector3& a, const Vector3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
bool same(const b::UnrealQuaternion& a, const b::UnrealQuaternion& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }
bool same(const b::UnrealPose& a, const b::UnrealPose& b)
{
	return same(a.locationCm, b.locationCm) && same(a.rotation, b.rotation) && same(a.velocityCmPerSecond, b.velocityCmPerSecond) &&
		same(a.angularVelocityRadPerSecond, b.angularVelocityRadPerSecond);
}

std::string text(const Vector3& v) { return "(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ", " + std::to_string(v.z) + ")"; }

// Check (a): literal anchors. Returns an empty string on success, else the first failing anchor.
std::string checkAnchors(const Conversion& c)
{
	struct Anchor { Vector3 pec; Vector3 ue; const char* name; };
	const Anchor locations[] = {
		{{1.0, 0.0, 0.0}, {0.0, 100.0, 0.0}, "PEC (1,0,0) m -> UE (0,100,0) cm"},
		{{0.0, 1.0, 0.0}, {0.0, 0.0, 100.0}, "PEC (0,1,0) m -> UE (0,0,100) cm"},
		{{0.0, 0.0, 1.0}, {-100.0, 0.0, 0.0}, "PEC (0,0,1) m -> UE (-100,0,0) cm"},
		{{5.0, 3.0, 0.0}, {0.0, 500.0, 300.0}, "crate start (5,3,0) m -> (0,500,300) cm"},
		{{5.0, 3.0, 7.0}, {-700.0, 500.0, 300.0}, "starting eye (5,3,7) m -> (-700,500,300) cm"},
		{{0.0, 0.0, -2.4}, {240.0, 0.0, 0.0}, "center-shot velocity 2.4 m/s along PEC -Z -> 240 cm/s along UE +X"},
	};
	for (const Anchor& a : locations) {
		const Vector3 got = c.location(a.pec);
		if (!same(got, a.ue)) return std::string(a.name) + ": got " + text(got);
	}
	// PEC 90 deg about +Y -> FQuat(0, 0, -sin 45, cos 45); it maps UE +Y to UE +X.
	const b::UnrealQuaternion q = c.rotation({sin45, 0.0, sin45, 0.0});
	if (!(near(q.x, 0.0) && near(q.y, 0.0) && near(q.z, -sin45) && near(q.w, sin45)))
		return "PEC 90 deg about +Y -> FQuat(0, 0, -sin45, cos45)";
	if (!near(mul(ueMatrix(q), {0.0, 1.0, 0.0}), {1.0, 0.0, 0.0})) return "UE -90 deg about +Z maps +Y to +X";
	// Off-center spin +2.748 rad/s about PEC +Y -> -2.748 rad/s about UE +Z.
	if (!same(c.angular({0.0, 2.748, 0.0}), {0.0, 0.0, -2.748})) return "spin +2.748 about PEC +Y -> -2.748 about UE +Z";
	return {};
}

struct Lcg {
	std::uint64_t state;
	double next() // uniform in [-1, 1)
	{
		state = state * 6364136223846793005ull + 1442695040888963407ull;
		return static_cast<double>(state >> 11) * (2.0 / 9007199254740992.0) - 1.0;
	}
};

// Check (b): 200 pseudo-random unit quaternions and vectors.
std::string checkRandom(const Conversion& c)
{
	Lcg rng{0x5EC0A7E5ull};
	for (int i = 0; i < 200; ++i) {
		b::PecQuaternion q{rng.next(), rng.next(), rng.next(), rng.next()};
		const double n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
		q = {q.w / n, q.x / n, q.y / n, q.z / n};
		const Vector3 v{rng.next() * 10.0, rng.next() * 10.0, rng.next() * 10.0};
		const Mat3 ue = ueMatrix(c.rotation(q));
		const Vector3 lhs = mul(ue, mul(M, v));
		const Vector3 rhs = mul(M, mul(pecMatrix(q), v));
		if (!near(lhs, rhs)) return "sample " + std::to_string(i) + ": R_UE (M v) != M (R v)";
		for (int r = 0; r < 3; ++r)
			for (int s = 0; s < 3; ++s) {
				const double d = ue[r][0] * ue[s][0] + ue[r][1] * ue[s][1] + ue[r][2] * ue[s][2];
				if (!near(d, r == s ? 1.0 : 0.0)) return "sample " + std::to_string(i) + ": converted rotation not orthonormal";
			}
		const double det = ue[0][0] * (ue[1][1] * ue[2][2] - ue[1][2] * ue[2][1]) - ue[0][1] * (ue[1][0] * ue[2][2] - ue[1][2] * ue[2][0]) +
			ue[0][2] * (ue[1][0] * ue[2][1] - ue[1][1] * ue[2][0]);
		if (!near(det, 1.0)) return "sample " + std::to_string(i) + ": determinant != +1";
		const Vector3 m = mul(M, v);
		if (!near(c.location(v), {100.0 * m.x, 100.0 * m.y, 100.0 * m.z})) return "sample " + std::to_string(i) + ": location != 100 M p";
		// Angular velocity is axial: w_UE = det(M) M w, so R_UE's derivative matches.
		if (!near(c.angular(v), {-m.x, -m.y, -m.z})) return "sample " + std::to_string(i) + ": angular velocity != det(M) M w";
	}
	return {};
}

std::uint32_t bits(float value)
{
	std::uint32_t out;
	std::memcpy(&out, &value, 4);
	return out;
}
bool sameBits(double fromBridge, float direct) { return bits(static_cast<float>(fromBridge)) == bits(direct) && static_cast<double>(direct) == fromBridge; }
bool sameBits(const Vector3& v, const std::array<float, 3>& f) { return sameBits(v.x, f[0]) && sameBits(v.y, f[1]) && sameBits(v.z, f[2]); }

enum class Preset { Center, OffCenter, Mirrored };

bool fireBridge(b::Session* s, Preset p)
{
	switch (p) {
	case Preset::Center: return b::fireCenter(s);
	case Preset::OffCenter: return b::fireOffCenter(s, 0.2);
	case Preset::Mirrored: return b::fireOffCenter(s, -0.2);
	}
	return false;
}
bool fireDirect(street_crate::CrateScene& scene, Preset p)
{
	switch (p) {
	case Preset::Center: return scene.fireCenter() == street_crate::LaunchResult::Launched;
	case Preset::OffCenter: return scene.fireOffCenter(0.2) == street_crate::LaunchResult::Launched;
	case Preset::Mirrored: return scene.fireOffCenter(-0.2) == street_crate::LaunchResult::Launched;
	}
	return false;
}
const char* presetName(Preset p) { return p == Preset::Center ? "center" : (p == Preset::OffCenter ? "+0.2 m" : "-0.2 m"); }

// Checks (d) and (e) for one preset.
int checkShot(b::Session* session, street_crate::CrateScene& direct, Preset preset)
{
	char message[256] = {};
	std::string error;
	CHECK(b::reset(session, message, sizeof message), presetName(preset) << ": bridge reset failed: " << message);
	CHECK(direct.reset(error), presetName(preset) << ": direct reset failed: " << error);
	CHECK(fireBridge(session, preset), presetName(preset) << ": bridge launch refused");
	CHECK(fireDirect(direct, preset), presetName(preset) << ": direct launch refused");
	b::Shot shot = b::Shot::None;
	CHECK(b::lastShot(session, shot) && shot == (preset == Preset::Center ? b::Shot::Center : b::Shot::OffCenter),
		presetName(preset) << ": last shot");
	std::array<Vector3, 16> bridgeProjectiles{};
	std::array<Vector3, 16> ueLocations{};
	bool moved = false;
	for (std::size_t tick = 0; tick <= shotSteps; ++tick) {
		if (tick > 0) {
			b::PecCrateState before{};
			CHECK(b::crateState(session, before), "crateState before step");
			std::size_t beforeCount = 0;
			std::array<Vector3, 16> beforeProjectiles{};
			CHECK(b::projectilePositions(session, beforeProjectiles.data(), beforeProjectiles.size(), beforeCount), "positions before step");
			CHECK(b::step(session), presetName(preset) << ": bridge step " << tick << " failed");
			CHECK(direct.step(), presetName(preset) << ": direct step " << tick << " failed");
			std::uint64_t ticks = 0;
			CHECK(b::tickCount(session, ticks) && ticks == tick, "tick count");
			// (e) interpolation ends and unit length in between.
			b::PecCrateState after{};
			CHECK(b::crateState(session, after), "crateState after step");
			b::UnrealPose pose{};
			CHECK(b::interpolatedCratePose(session, 0.0, pose) && same(pose, b::toUnrealPose(before)),
				presetName(preset) << ": alpha 0 != converted previous step (tick " << tick << ")");
			CHECK(b::interpolatedCratePose(session, 1.0, pose) && same(pose, b::toUnrealPose(after)),
				presetName(preset) << ": alpha 1 != converted current step (tick " << tick << ")");
			for (double alpha : {0.25, 0.5, 0.75}) {
				CHECK(b::interpolatedCratePose(session, alpha, pose), "interpolated pose");
				const b::UnrealQuaternion& r = pose.rotation;
				CHECK(near(std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w), 1.0),
					presetName(preset) << ": interpolated orientation not unit length (tick " << tick << ")");
			}
			std::size_t count = 0;
			CHECK(b::interpolatedProjectileLocationsCm(session, 1.0, ueLocations.data(), ueLocations.size(), count), "projectile locations");
			std::size_t current = 0;
			CHECK(b::projectilePositions(session, bridgeProjectiles.data(), bridgeProjectiles.size(), current) && current == count, "projectile count");
			for (std::size_t i = 0; i < count; ++i)
				CHECK(same(ueLocations[i], b::toUnrealLocationCm(bridgeProjectiles[i])), "projectile alpha 1 != converted current");
			// Single projectile that existed before the step: alpha 0 is its converted previous position.
			if (count == 1 && beforeCount == 1) {
				CHECK(b::interpolatedProjectileLocationsCm(session, 0.0, ueLocations.data(), ueLocations.size(), count), "projectile alpha 0");
				CHECK(same(ueLocations[0], b::toUnrealLocationCm(beforeProjectiles[0])), "projectile alpha 0 != converted previous");
			}
		}
		// (d) bitwise identity with the directly driven scene.
		b::PecCrateState state{};
		CHECK(b::crateState(session, state), "crateState");
		physics::experimental::DynamicBoxBody body{};
		CHECK(direct.crate(body), "direct crate");
		const bool identical = sameBits(state.position, body.position) && sameBits(state.orientation.w, body.orientation[0]) &&
			sameBits(state.orientation.x, body.orientation[1]) && sameBits(state.orientation.y, body.orientation[2]) &&
			sameBits(state.orientation.z, body.orientation[3]) && sameBits(state.velocity, body.velocity) &&
			sameBits(state.angularVelocity, body.angularVelocity) && sameBits(state.halfExtents, body.halfExtents) &&
			sameBits(state.mass, body.mass);
		CHECK(identical, presetName(preset) << ": bridge crate state differs from the direct scene at tick " << tick);
		std::vector<physics::experimental::SphereSnapshot> spheres;
		CHECK(direct.projectiles(spheres), "direct projectiles");
		std::size_t count = 0;
		CHECK(b::projectilePositions(session, bridgeProjectiles.data(), bridgeProjectiles.size(), count), "bridge projectiles");
		CHECK(count == spheres.size(), presetName(preset) << ": projectile count differs at tick " << tick);
		for (std::size_t i = 0; i < count; ++i)
			CHECK(sameBits(bridgeProjectiles[i], spheres[i].body.position), presetName(preset) << ": projectile differs at tick " << tick);
		moved = moved || state.velocity.x != 0.0 || state.velocity.y != 0.0 || state.velocity.z != 0.0;
	}
	CHECK(moved, presetName(preset) << ": the crate never moved");
	b::UnrealPose pose{};
	CHECK(!b::interpolatedCratePose(session, std::nan(""), pose), "NaN alpha is rejected");
	return 0;
}

// (f) noexcept on every header function.
using namespace crate_unreal_bridge;
static_assert(noexcept(toUnrealLocationCm(Vector3{})), "noexcept");
static_assert(noexcept(toUnrealVelocityCmPerSecond(Vector3{})), "noexcept");
static_assert(noexcept(toUnrealDirection(Vector3{})), "noexcept");
static_assert(noexcept(toUnrealRotation(PecQuaternion{})), "noexcept");
static_assert(noexcept(toUnrealAngularVelocity(Vector3{})), "noexcept");
static_assert(noexcept(toUnrealPose(PecCrateState{})), "noexcept");
static_assert(noexcept(pecLocalFaceNormal(Face::Blue)), "noexcept");
static_assert(noexcept(unrealLocalFaceNormal(Face::Blue)), "noexcept");
static_assert(noexcept(faceColor(Face::Blue)), "noexcept");
static_assert(noexcept(stripeColor()), "noexcept");
static_assert(noexcept(projectileColor()), "noexcept");
static_assert(noexcept(stripeLow()), "noexcept");
static_assert(noexcept(stripeHigh()), "noexcept");
static_assert(noexcept(faceName(Face::Blue)), "noexcept");
static_assert(noexcept(shotName(Shot::None)), "noexcept");
static_assert(noexcept(sceneConstants()), "noexcept");
static_assert(noexcept(createSession(nullptr, std::declval<Session*&>(), nullptr, 0)), "noexcept");
static_assert(noexcept(destroySession(nullptr)), "noexcept");
static_assert(noexcept(reset(nullptr, nullptr, 0)), "noexcept");
static_assert(noexcept(fireCenter(nullptr)), "noexcept");
static_assert(noexcept(fireOffCenter(nullptr, 0.0)), "noexcept");
static_assert(noexcept(step(nullptr)), "noexcept");
static_assert(noexcept(tickCount(nullptr, std::declval<std::uint64_t&>())), "noexcept");
static_assert(noexcept(lastShot(nullptr, std::declval<Shot&>())), "noexcept");
static_assert(noexcept(status(nullptr, std::declval<Status&>())), "noexcept");
static_assert(noexcept(crateState(nullptr, std::declval<PecCrateState&>())), "noexcept");
static_assert(noexcept(projectileCount(nullptr, std::declval<std::size_t&>())), "noexcept");
static_assert(noexcept(projectilePositions(nullptr, nullptr, 0, std::declval<std::size_t&>())), "noexcept");
static_assert(noexcept(interpolatedCratePose(nullptr, 0.0, std::declval<UnrealPose&>())), "noexcept");
static_assert(noexcept(interpolatedProjectileLocationsCm(nullptr, 0.0, nullptr, 0, std::declval<std::size_t&>())), "noexcept");

} // namespace

int main()
{
	const Conversion bridge{bridgeLocation, bridgeRotation, bridgeAngular};
	const Conversion scaleMutant{wrongScaleLocation, bridgeRotation, bridgeAngular};
	const Conversion quaternionMutant{bridgeLocation, wrongRotation, bridgeAngular};

	// (a) and (b) on the bridge.
	std::string why = checkAnchors(bridge);
	CHECK(why.empty(), "(a) literal anchor: " << why);
	why = checkRandom(bridge);
	CHECK(why.empty(), "(b) random rotations: " << why);

	// Remaining anchors: velocity, direction, faces, scene constants.
	CHECK(same(b::toUnrealVelocityCmPerSecond({0.0, 0.0, -2.4}), {240.0, 0.0, 0.0}), "(a) 2.4 m/s along -Z -> 240 cm/s along +X");
	const b::SceneConstants scene = b::sceneConstants();
	CHECK(same(b::toUnrealLocationCm(scene.startEyeMetres), {-700.0, 500.0, 300.0}), "(a) starting eye -> (-700, 500, 300) cm");
	const Vector3 look{scene.startTargetMetres.x - scene.startEyeMetres.x, scene.startTargetMetres.y - scene.startEyeMetres.y,
		scene.startTargetMetres.z - scene.startEyeMetres.z};
	CHECK(same(b::toUnrealDirection(look), {7.0, 0.0, 0.0}), "(a) starting camera looks along UE +X");
	CHECK(near(b::toUnrealLocationCm({scene.offCenterOffsetMetres, 0.0, 0.0}), {0.0, 20.0, 0.0}),
		"(a) off-center offset 0.2 m along PEC +X -> 20 cm along UE +Y");
	CHECK(scene.fixedStepSeconds == static_cast<double>(1.0f / 60.0f) && scene.crateHalfExtentMetres == 0.5 &&
			scene.projectileRadiusMetres == 0.25 && scene.maxProjectiles == 8,
		"scene constants");
	struct FaceAnchor { b::Face face; Vector3 pec; Vector3 ue; };
	const FaceAnchor faces[] = {
		{b::Face::Blue, {0, 0, 1}, {-1, 0, 0}}, {b::Face::Orange, {0, 0, -1}, {1, 0, 0}},
		{b::Face::Red, {1, 0, 0}, {0, 1, 0}}, {b::Face::Cyan, {-1, 0, 0}, {0, -1, 0}},
		{b::Face::Yellow, {0, 1, 0}, {0, 0, 1}}, {b::Face::Purple, {0, -1, 0}, {0, 0, -1}},
	};
	for (const FaceAnchor& f : faces) {
		CHECK(same(b::pecLocalFaceNormal(f.face), f.pec), "(a) PEC face normal of " << b::faceName(f.face));
		CHECK(same(b::unrealLocalFaceNormal(f.face), f.ue), "(a) UE face normal of " << b::faceName(f.face));
	}
	const b::Color blue = b::faceColor(b::Face::Blue);
	CHECK(blue.r == 0.18f && blue.g == 0.38f && blue.b == 0.90f, "blue face color as in street_demo");

	// (c) mutation sensitivity: each mutant fails both (a) and (b).
	CHECK(!checkAnchors(scaleMutant).empty(), "(c) scale-1 mutant must fail the anchors");
	CHECK(!checkRandom(scaleMutant).empty(), "(c) scale-1 mutant must fail the random check");
	CHECK(!checkAnchors(quaternionMutant).empty(), "(c) (x, y, z, w) quaternion mutant must fail the anchors");
	CHECK(!checkRandom(quaternionMutant).empty(), "(c) (x, y, z, w) quaternion mutant must fail the random check");
	std::cout << "mutants: scale-1 anchors '" << checkAnchors(scaleMutant) << "', random '" << checkRandom(scaleMutant)
			  << "'; quaternion anchors '" << checkAnchors(quaternionMutant) << "', random '" << checkRandom(quaternionMutant) << "'\n";

	// (f) failure paths.
	{
		char message[256] = {'x', '\0'};
		b::Session* failed = reinterpret_cast<b::Session*>(&message); // overwritten with nullptr
		CHECK(!b::createSession("missing/street_segment_missing.glb", failed, message, sizeof message), "(f) missing GLB must fail");
		CHECK(failed == nullptr, "(f) failed createSession sets the session to nullptr");
		CHECK(std::strlen(message) > 0, "(f) failure message is non-empty");
		std::cout << "missing GLB message: " << message << '\n';
		char tiny[4] = {};
		CHECK(!b::createSession("missing.glb", failed, tiny, sizeof tiny) && std::strlen(tiny) == 3, "(f) message truncated and terminated");
		CHECK(!b::createSession(nullptr, failed, message, sizeof message), "(f) null path fails");
		std::uint64_t tick = 0;
		b::Shot shot = b::Shot::None;
		b::Status status{};
		b::PecCrateState state{};
		std::size_t count = 0;
		Vector3 positions[2];
		b::UnrealPose pose{};
		CHECK(!b::reset(failed, message, sizeof message) && !b::fireCenter(failed) && !b::fireOffCenter(failed, 0.2) && !b::step(failed) &&
				!b::tickCount(failed, tick) && !b::lastShot(failed, shot) && !b::status(failed, status) && !b::crateState(failed, state) &&
				!b::projectileCount(failed, count) && !b::projectilePositions(failed, positions, 2, count) &&
				!b::interpolatedCratePose(failed, 0.5, pose) && !b::interpolatedProjectileLocationsCm(failed, 0.5, positions, 2, count),
			"(f) every call on a failed session returns false");
		b::destroySession(failed);
	}

	// (d) and (e) against a directly driven scene.
	b::Session* session = nullptr;
	char message[512] = {};
	CHECK(b::createSession(STREET_SEGMENT_GLB_PATH, session, message, sizeof message), "createSession: " << message);
	street_asset::StreetAsset asset;
	std::string error;
	CHECK(street_asset::loadStreetAssetFile(STREET_SEGMENT_GLB_PATH, asset, error), "direct asset load: " << error);
	street_crate::CrateScene direct(std::move(asset));
	b::Status initial{};
	CHECK(b::status(session, initial) && initial.tick == 0 && initial.lastShot == b::Shot::None && initial.crateSpeedMetresPerSecond == 0.0 &&
			initial.projectileCount == 0,
		"initial status");
	b::UnrealPose start{};
	CHECK(b::interpolatedCratePose(session, 0.5, start) && same(start.locationCm, {0.0, 500.0, 300.0}) &&
			same(start.rotation, b::UnrealQuaternion{0.0, 0.0, 0.0, 1.0}),
		"crate starts at UE (0, 500, 300) cm, unrotated");
	for (Preset p : {Preset::Center, Preset::OffCenter, Preset::Mirrored}) {
		if (checkShot(session, direct, p) != 0) {
			b::destroySession(session);
			return 1;
		}
	}
	b::Status last{};
	CHECK(b::status(session, last) && last.tick == shotSteps && last.crateSpinRadiansPerSecond > 1.5, "status after the mirrored shot");
	std::cout << "mirrored shot after " << last.tick << " ticks: speed " << last.crateSpeedMetresPerSecond << " m/s, spin "
			  << last.crateSpinRadiansPerSecond << " rad/s, projectiles " << last.projectileCount << '\n';
	b::destroySession(session);
	std::cout << "test_crate_unreal_bridge: all checks passed\n";
	return 0;
}
