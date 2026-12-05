#include "experimental/SimulationWorld.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

// M4a RB-002: sphere-to-oriented-cube ("crate") contact with angular impulse.
//
// 1. Detection boundary: for a face, an edge and a corner of an axis-aligned crate, a crate
//    rotated 30 degrees about Y, a crate rotated 45 degrees about the oblique axis (1, 2, 3) and
//    the composition of both rotations, the test finds with its own double-precision reference
//    (quaternion sandwich q v q*, not the world's matrix code) the last float sphere coordinate T
//    along one world axis that still touches, then checks that the world reports contact at T and
//    one nextafter step inside, and no contact one nextafter step outside. "Contact" is observed
//    as a changed sphere velocity after one step (the crate approaches a resting sphere at 16 m/s
//    with dt = 1/64 and arrives exactly at the origin, so the tested geometry is exact).
// 2. Center inside the cube: exits through the nearest face, ties in X, Y, Z order with the
//    minimum face before the maximum face.
// 3. Conservation scenarios (restitution 0, 0.5, 1; zero gravity; one sphere, one crate): centered
//    face hit, off-center +d and -d, edge hit, face hit on a crate rotated 30 degrees about Y.
//    Every quantity is computed in double from the public getters, about the fixed world origin
//    O = (-2.0, 3.0, 1.5), which is neither a center of mass nor the contact point. The interval
//    runs from the last step before contact (state B) to the first step after separation (or the
//    step cap for pairs that stay touching), and every step in it is checked against B.
//
// Tolerances (epsilon = FLT_EPSILON = 2^-23, S = steps since B, iters = contact iterations = 4).
// Every stored float is rounded once per write (relative error <= epsilon / 2); velocities are
// written once per resolution (at most iters per step) and positions once per integration plus
// once per resolution, so k = 2 covers the rounding of both bodies (each term <= epsilon / 2 per
// component, summed over two bodies and the vector norm's sqrt(3) < 2):
//   tol_P = 2 * epsilon * (S * iters + 1) * M,
//       M = max over the interval of m_s |v_s| + m_c |v_c|.
//   tol_L = 2 * epsilon * (S * (iters + 1) + 1) * Lambda + C_corr,
//       Lambda = max over the interval of sum_b (|x_b| + |x_b - O|) m_b |v_b| + I_c |w_c|
//       (position rounding is relative to |x_b|, velocity rounding acts on the lever |x_b - O|).
//       C_corr bounds the linear positional correction: it moves the sphere by +delta_s n and
//       the crate by -delta_c n with m_s delta_s = m_c delta_c = mu delta (mu the reduced mass),
//       which changes L about O by mu delta n x (v_s - v_c). The penetration resolved in step i is
//       at most the relative approach in that step, delta_i <= (u_{i-1} + |w_{i-1}| h sqrt(3)) dt
//       with u = |v_s - v_c|, so C_corr = sum_i mu (u_{i-1} + |w_{i-1}| h sqrt(3)) dt t_i, where
//       t_i = |n_i x (v_s - v_c)| at the end of step i, n_i the test's reference contact normal
//       (|v_s - v_c| if the center is inside the cube). The correction moves both bodies along
//       n_i, so the closest feature point and n_i are unchanged by it. For a face hit with the
//       velocity along the normal t_i = 0 and only rounding remains.
//   tol_K = 4 * epsilon * (S * iters + 1) * K_B  (K is quadratic in the rounded velocities).
// The closed-form spin check uses the single-contact solution
//   j = (1 + e) v0 / (1/m_s + 1/m_c + I^-1 |r x n|^2), w = -I^-1 (r x n) j, I^-1 = 6 / (m_c (2h)^2),
// computed here from the scenario's planned geometry r = (h, 0, d), n = (1, 0, 0).

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

using Vec = std::array<double, 3>;
constexpr double pi = 3.14159265358979323846;
constexpr double epsilon = FLT_EPSILON;

Vec toVec(const std::array<float, 3>& v) { return {v[0], v[1], v[2]}; }
Vec sub(const Vec& a, const Vec& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec add(const Vec& a, const Vec& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec scale(const Vec& a, double s) { return {a[0] * s, a[1] * s, a[2] * s}; }
double dot(const Vec& a, const Vec& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec cross(const Vec& a, const Vec& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double norm(const Vec& a) { return std::sqrt(dot(a, a)); }

// Rotates v by the unit quaternion q = (w, x, y, z): v' = v + 2 w (u x v) + 2 u x (u x v).
Vec rotate(const std::array<float, 4>& q, const Vec& v, bool inverse = false)
{
	const double w = q[0];
	const Vec u = inverse ? Vec{-static_cast<double>(q[1]), -static_cast<double>(q[2]), -static_cast<double>(q[3])}
		: Vec{q[1], q[2], q[3]};
	const Vec t = scale(cross(u, v), 2.0);
	return add(add(v, scale(t, w)), cross(u, t));
}

std::array<float, 4> axisAngle(Vec axis, double degrees)
{
	axis = scale(axis, 1.0 / norm(axis));
	const double half = degrees * pi / 360.0;
	return {static_cast<float>(std::cos(half)), static_cast<float>(std::sin(half) * axis[0]),
		static_cast<float>(std::sin(half) * axis[1]), static_cast<float>(std::sin(half) * axis[2])};
}

std::array<float, 4> multiply(const std::array<float, 4>& a, const std::array<float, 4>& b)
{
	const double aw = a[0], ax = a[1], ay = a[2], az = a[3], bw = b[0], bx = b[1], by = b[2], bz = b[3];
	const double w = aw * bw - ax * bx - ay * by - az * bz;
	const double x = aw * bx + ax * bw + ay * bz - az * by;
	const double y = aw * by - ax * bz + ay * bw + az * bx;
	const double z = aw * bz + ax * by - ay * bx + az * bw;
	const double length = std::sqrt(w * w + x * x + y * y + z * z);
	return {static_cast<float>(w / length), static_cast<float>(x / length), static_cast<float>(y / length), static_cast<float>(z / length)};
}

// Test-side reference closest point (local frame) and squared distance.
double referenceDistanceSquared(const std::array<float, 3>& sphere, const DynamicBoxBody& crate, int* clampedAxes = nullptr)
{
	const Vec local = rotate(crate.orientation, sub(toVec(sphere), toVec(crate.position)), true);
	double sum = 0.0;
	int clamped = 0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double h = crate.halfExtents[axis];
		double closest = local[axis];
		if (closest > h) { closest = h; ++clamped; }
		if (closest < -h) { closest = -h; ++clamped; }
		sum += (local[axis] - closest) * (local[axis] - closest);
	}
	if (clampedAxes) *clampedAxes = clamped;
	return sum;
}

// Test-side reference contact normal (world, from the crate toward the sphere); false when the
// center is inside the cube (then the caller uses the full relative speed as the bound).
bool referenceNormal(const std::array<float, 3>& sphere, const DynamicBoxBody& crate, Vec& normal)
{
	const Vec local = rotate(crate.orientation, sub(toVec(sphere), toVec(crate.position)), true);
	Vec offset{};
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double h = crate.halfExtents[axis];
		offset[axis] = local[axis] - (std::max)(-h, (std::min)(local[axis], h));
	}
	const double length = norm(offset);
	if (length == 0.0) return false;
	normal = rotate(crate.orientation, scale(offset, 1.0 / length));
	return true;
}

bool referenceTouches(const std::array<float, 3>& sphere, float radius, const DynamicBoxBody& crate)
{
	return referenceDistanceSquared(sphere, crate) <= static_cast<double>(radius) * radius;
}

DynamicBoxBody makeCrate(std::array<float, 3> position, std::array<float, 4> orientation, std::array<float, 3> velocity = {0, 0, 0},
	float halfExtent = 0.5f, float mass = 2.0f)
{
	return {position, orientation, velocity, {0.0f, 0.0f, 0.0f}, {halfExtent, halfExtent, halfExtent}, mass};
}

bool sameBits(const void* a, const void* b, std::size_t size) { return std::memcmp(a, b, size) == 0; }

// Field-wise bitwise equality (struct padding is not compared).
bool sameSphere(const SphereBody& a, const SphereBody& b)
{
	return sameBits(a.position.data(), b.position.data(), sizeof(a.position)) &&
		sameBits(a.velocity.data(), b.velocity.data(), sizeof(a.velocity)) && sameBits(&a.radius, &b.radius, sizeof(a.radius)) &&
		a.isStatic == b.isStatic && sameBits(&a.mass, &b.mass, sizeof(a.mass));
}

bool sameCrate(const DynamicBoxBody& a, const DynamicBoxBody& b)
{
	return sameBits(a.position.data(), b.position.data(), sizeof(a.position)) &&
		sameBits(a.orientation.data(), b.orientation.data(), sizeof(a.orientation)) &&
		sameBits(a.velocity.data(), b.velocity.data(), sizeof(a.velocity)) &&
		sameBits(a.angularVelocity.data(), b.angularVelocity.data(), sizeof(a.angularVelocity)) &&
		sameBits(a.halfExtents.data(), b.halfExtents.data(), sizeof(a.halfExtents)) && sameBits(&a.mass, &b.mass, sizeof(a.mass));
}

// Orientation that free integration with zero angular velocity leaves bitwise unchanged.
bool fixedOrientation(const std::array<float, 4>& start, std::array<float, 4>& result)
{
	SimulationWorld world(1, 1.0f / 64.0f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, {}, FloorConfiguration{false});
	const BodyId id = world.addDynamicBox(makeCrate({0.0f, 0.0f, 0.0f}, start));
	if (id == invalidBodyId) return false;
	DynamicBoxBody body{};
	world.getDynamicBox(id, body);
	for (int attempt = 0; attempt < 16; ++attempt) {
		const std::array<float, 4> before = body.orientation;
		if (!world.step() || !world.getDynamicBox(id, body)) return false;
		if (sameBits(before.data(), body.orientation.data(), sizeof(before))) { result = before; return true; }
	}
	return false;
}

// --- 1. detection boundary ---------------------------------------------------------------------

struct Feature {
	const char* name;
	Vec point; // on the cube surface, local frame
	Vec direction; // outward, local frame
	int clampedAxes; // expected number of clamped axes at the boundary
};

// One step in which the crate (at rest orientation, centered at the origin after the step)
// moves toward a sphere at rest whose coordinate on `axis` is `target`. The crate starts at
// -0.25 * sign on that axis with velocity 16 * sign and dt = 1/64, so its integrated position is
// exactly the origin. Returns 1 if the world changed the sphere's velocity (contact), 0 if not,
// -1 on a test setup error.
int detectAt(const DynamicBoxBody& crate, std::array<float, 3> spherePosition, float radius, std::size_t axis, double sign, float target)
{
	constexpr float dt = 1.0f / 64.0f;
	DynamicBoxBody moving = crate;
	moving.position = {0.0f, 0.0f, 0.0f};
	moving.position[axis] = static_cast<float>(-0.25 * sign);
	moving.velocity = {0.0f, 0.0f, 0.0f};
	moving.velocity[axis] = static_cast<float>(16.0 * sign);
	SimulationWorld world(4, dt, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, {}, FloorConfiguration{false});
	const BodyId crateId = world.addDynamicBox(moving);
	spherePosition[axis] = target;
	const BodyId sphereId = world.addSphere({spherePosition, {0.0f, 0.0f, 0.0f}, radius, false, 1.0f});
	if (crateId == invalidBodyId || sphereId == invalidBodyId || !world.step()) return -1;
	SphereBody sphere{};
	DynamicBoxBody after{};
	world.getSphere(sphereId, sphere);
	world.getDynamicBox(crateId, after);
	if (!sameBits(after.orientation.data(), crate.orientation.data(), sizeof(crate.orientation))) return -1;
	if (after.velocity == moving.velocity && !(after.position == std::array<float, 3>{0.0f, 0.0f, 0.0f})) return -1;
	return sphere.velocity != std::array<float, 3>{0.0f, 0.0f, 0.0f} ? 1 : 0;
}

int detectionBoundary()
{
	const float h = 0.5f;
	const float radius = 0.25f;
	const std::array<float, 3> center{0.0f, 0.0f, 0.0f};
	const double s2 = 1.0 / std::sqrt(2.0), s3 = 1.0 / std::sqrt(3.0);
	const Feature features[] = {
		{"face", {h, 0.1, -0.15}, {1.0, 0.0, 0.0}, 1},
		{"edge", {h, h, 0.1}, {s2, s2, 0.0}, 2},
		{"corner", {h, h, h}, {s3, s3, s3}, 3},
	};
	struct Orientation { const char* name; std::array<float, 4> q; };
	const std::array<float, 4> y30 = axisAngle({0.0, 1.0, 0.0}, 30.0);
	const std::array<float, 4> oblique45 = axisAngle({1.0, 2.0, 3.0}, 45.0);
	const Orientation orientations[] = {
		{"axis-aligned", {1.0f, 0.0f, 0.0f, 0.0f}},
		{"30deg about Y", y30},
		{"45deg about (1,2,3)", oblique45},
		{"45deg (1,2,3) after 30deg Y", multiply(oblique45, y30)},
	};
	for (const Orientation& orientation : orientations) {
		std::array<float, 4> q{};
		CHECK(fixedOrientation(orientation.q, q), "no fixed-point orientation for " << orientation.name);
		const DynamicBoxBody crate = makeCrate(center, q, {0.0f, 0.0f, 0.0f}, h);
		for (const Feature& feature : features) {
			const Vec normal = rotate(q, feature.direction);
			std::size_t axis = 0;
			for (std::size_t k = 1; k < 3; ++k) if (std::fabs(normal[k]) > std::fabs(normal[axis])) axis = k;
			const double sign = normal[axis] > 0.0 ? 1.0 : -1.0;
			const Vec inside = rotate(q, add(feature.point, scale(feature.direction, 0.5 * radius)));
			std::array<float, 3> position{static_cast<float>(inside[0]), static_cast<float>(inside[1]), static_cast<float>(inside[2])};
			auto at = [&](float coordinate) { std::array<float, 3> p = position; p[axis] = coordinate; return p; };
			float in = position[axis];
			float out = static_cast<float>(position[axis] + sign * 2.0);
			CHECK(referenceTouches(at(in), radius, crate) && !referenceTouches(at(out), radius, crate),
				"bad bracket " << orientation.name << " " << feature.name);
			while (true) {
				const float next = std::nextafter(in, out);
				if (next == out) break;
				float mid = static_cast<float>(0.5 * (static_cast<double>(in) + out));
				if (mid == in) mid = next;
				if (mid == out) mid = next;
				if (referenceTouches(at(mid), radius, crate)) in = mid; else out = mid;
			}
			const float touching = in;
			const float outside = out;
			const float inner = std::nextafter(touching, static_cast<float>(-sign * FLT_MAX));
			int clamped = 0;
			const double distanceSquared = referenceDistanceSquared(at(touching), crate, &clamped);
			CHECK(clamped == feature.clampedAxes, orientation.name << " " << feature.name << ": boundary on wrong feature (clamped " << clamped << ")");
			const int atTouching = detectAt(crate, position, radius, axis, sign, touching);
			const int atOutside = detectAt(crate, position, radius, axis, sign, outside);
			const int atInner = detectAt(crate, position, radius, axis, sign, inner);
			std::cout << std::setprecision(9) << "detect " << orientation.name << " " << feature.name << ": axis " << axis
				<< (sign > 0 ? " +" : " -") << " T=" << touching << " (|d|^2 - r^2 = " << std::setprecision(3)
				<< distanceSquared - static_cast<double>(radius) * radius << ") inside/T/outside = " << atInner << "/" << atTouching
				<< "/" << atOutside << '\n';
			CHECK(atTouching == 1 && atInner == 1 && atOutside == 0,
				orientation.name << " " << feature.name << ": detection boundary mismatch");
		}
	}
	// Exact touching (distance == radius in double) is contact: axis-aligned face at x = 0.75.
	{
		const DynamicBoxBody crate = makeCrate(center, {1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, h);
		CHECK(referenceDistanceSquared({0.75f, 0.1f, -0.15f}, crate) == 0.0625, "exact touching setup");
		CHECK(detectAt(crate, {0.75f, 0.1f, -0.15f}, radius, 0, 1.0, 0.75f) == 1, "exact touching is contact");
		CHECK(detectAt(crate, {0.75f, 0.1f, -0.15f}, radius, 0, 1.0, std::nextafter(0.75f, 1.0f)) == 0, "one ulp outside is no contact");
	}
	return 0;
}

// --- 2. center inside the cube -----------------------------------------------------------------

int centerInside()
{
	struct Case { std::array<float, 3> position; std::size_t axis; float sign; const char* name; };
	const Case cases[] = {
		{{0.25f, 0.0f, 0.0f}, 0, 1.0f, "nearest +X"},
		{{0.0f, 0.0f, 0.0f}, 0, -1.0f, "center: all tie, minimum X first"},
		{{0.25f, -0.25f, 0.0f}, 0, 1.0f, "tie +X / -Y: X first"},
		{{0.0f, 0.25f, 0.25f}, 1, 1.0f, "tie +Y / +Z: Y first"},
		{{0.0f, 0.0f, -0.25f}, 2, -1.0f, "nearest -Z"},
		{{0.0f, 0.0f, 0.5f}, 2, 1.0f, "on the +Z face"},
	};
	for (const Case& c : cases) {
		SimulationWorld world(4, 1.0f / 64.0f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, {}, FloorConfiguration{false});
		const BodyId crateId = world.addDynamicBox(makeCrate({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f, 0.0f}));
		const BodyId sphereId = world.addSphere({c.position, {0.0f, 0.0f, 0.0f}, 0.1f, false, 1.0f});
		CHECK(world.step(), "inside step");
		SphereBody sphere{};
		DynamicBoxBody crate{};
		world.getSphere(sphereId, sphere);
		world.getDynamicBox(crateId, crate);
		for (std::size_t axis = 0; axis < 3; ++axis) {
			const float moved = sphere.position[axis] - c.position[axis];
			if (axis == c.axis) CHECK(moved * c.sign > 0.0f && crate.position[axis] * c.sign < 0.0f, c.name << ": wrong exit face");
			else CHECK(moved == 0.0f && crate.position[axis] == 0.0f, c.name << ": moved off the exit axis");
		}
		// Sphere (1 kg) gets 2/3 of the depth, the crate (2 kg) 1/3; depth = face distance + radius.
		const double depth = 0.5 - c.sign * static_cast<double>(c.position[c.axis]) + 0.1;
		const double separation = static_cast<double>(sphere.position[c.axis]) - crate.position[c.axis] - c.position[c.axis];
		CHECK(std::fabs(c.sign * separation - depth) <= 1e-6, c.name << ": correction depth " << separation << " expected " << depth);
		std::cout << "inside " << c.name << ": exit axis " << c.axis << (c.sign > 0 ? " +" : " -") << " depth " << depth << '\n';
	}
	return 0;
}

// --- 3. conservation scenarios -----------------------------------------------------------------

struct Scenario {
	const char* name;
	std::array<float, 4> orientation;
	float lateral; // sphere z offset from the crate center
	bool closedForm; // face hit on an axis-aligned crate: closed-form spin check
};

struct Result {
	bool ok = true;
	Vec spin{};
	Vec crateVelocity{};
	Vec predictedAxis{}; // r x n_c at first contact, n_c = direction of the impulse on the crate
	double closedFormSpinY = 0.0;
	std::uint64_t contactStep = 0;
	std::uint64_t endStep = 0;
	bool separated = false;
	std::vector<SphereBody> sphereTrace;
	std::vector<DynamicBoxBody> crateTrace;
};

constexpr float conservationDt = 1.0f / 60.0f;
constexpr unsigned int iterations = 4;
constexpr float sphereMass = 1.0f;
constexpr float sphereRadius = 0.2f;
constexpr float crateMass = 2.0f;
constexpr float crateHalf = 0.5f;
constexpr float shotSpeed = 4.0f;
const std::array<float, 3> crateStart{0.4f, 1.3f, -0.3f};
const Vec origin{-2.0, 3.0, 1.5};

struct Totals { Vec P; Vec L; Vec orbitalSphere; Vec orbitalCrate; Vec spinTerm; double K; };

Totals totals(const SphereBody& s, const DynamicBoxBody& c)
{
	const double inertia = crateMass * (2.0 * crateHalf) * (2.0 * crateHalf) / 6.0;
	const Vec ps = scale(toVec(s.velocity), s.mass);
	const Vec pc = scale(toVec(c.velocity), c.mass);
	Totals t{};
	t.P = add(ps, pc);
	t.orbitalSphere = cross(sub(toVec(s.position), origin), ps);
	t.orbitalCrate = cross(sub(toVec(c.position), origin), pc);
	t.spinTerm = scale(toVec(c.angularVelocity), inertia);
	t.L = add(add(t.orbitalSphere, t.orbitalCrate), t.spinTerm);
	t.K = 0.5 * s.mass * dot(toVec(s.velocity), toVec(s.velocity)) + 0.5 * c.mass * dot(toVec(c.velocity), toVec(c.velocity)) +
		0.5 * inertia * dot(toVec(c.angularVelocity), toVec(c.angularVelocity));
	return t;
}

void printVec(const char* label, const Vec& v)
{
	std::cout << label << "(" << v[0] << ", " << v[1] << ", " << v[2] << ")";
}

Result runScenario(const Scenario& scenario, float restitution, bool broadphase, bool verbose)
{
	Result result{};
	SimulationWorld world(4, conservationDt, {0.0f, 0.0f, 0.0f}, iterations, restitution, 0.0f, {}, BroadphaseConfiguration{broadphase},
		FloorConfiguration{false});
	const BodyId crateId = world.addDynamicBox(makeCrate(crateStart, scenario.orientation, {0.0f, 0.0f, 0.0f}, crateHalf, crateMass));
	const std::array<float, 3> sphereStart{crateStart[0] + 1.5f, crateStart[1], crateStart[2] + scenario.lateral};
	const std::array<float, 3> shot{-shotSpeed, 0.0f, 0.0f};
	const BodyId sphereId = world.addSphere({sphereStart, shot, sphereRadius, false, sphereMass});
	if (crateId == invalidBodyId || sphereId == invalidBodyId) { result.ok = false; return result; }

	const double inertia = crateMass * (2.0 * crateHalf) * (2.0 * crateHalf) / 6.0;
	const double mu = static_cast<double>(sphereMass) * crateMass / (static_cast<double>(sphereMass) + crateMass);
	SphereBody sphere{}, before{};
	DynamicBoxBody crate{}, crateBefore{};
	world.getSphere(sphereId, sphere);
	world.getDynamicBox(crateId, crate);
	result.sphereTrace.push_back(sphere);
	result.crateTrace.push_back(crate);
	Totals reference{};
	bool started = false;
	double maxP = 0.0, maxL = 0.0, maxK = -1e300, M = 0.0, Lambda = 0.0, cCorr = 0.0;
	double tolP = 0.0, tolL = 0.0, tolK = 0.0;
	std::uint64_t S = 0;
	const std::uint64_t cap = 240;
	auto massTerm = [&](const SphereBody& s, const DynamicBoxBody& c) {
		return s.mass * norm(toVec(s.velocity)) + c.mass * norm(toVec(c.velocity));
	};
	auto leverTerm = [&](const SphereBody& s, const DynamicBoxBody& c) {
		const Vec xs = toVec(s.position), xc = toVec(c.position);
		return (norm(xs) + norm(sub(xs, origin))) * s.mass * norm(toVec(s.velocity)) +
			(norm(xc) + norm(sub(xc, origin))) * c.mass * norm(toVec(c.velocity)) + inertia * norm(toVec(c.angularVelocity));
	};
	for (std::uint64_t stepIndex = 1; stepIndex <= 600; ++stepIndex) {
		const SphereBody previous = sphere;
		const DynamicBoxBody previousCrate = crate;
		if (!world.step() || !world.getSphere(sphereId, sphere) || !world.getDynamicBox(crateId, crate)) { result.ok = false; return result; }
		result.sphereTrace.push_back(sphere);
		result.crateTrace.push_back(crate);
		if (!started) {
			if (sphere.velocity == shot) continue;
			started = true;
			before = previous;
			crateBefore = previousCrate;
			reference = totals(before, crateBefore);
			result.contactStep = stepIndex;
			M = massTerm(before, crateBefore);
			Lambda = leverTerm(before, crateBefore);
			// Predicted spin axis from the contact geometry at the contact step, from the test's
			// reference: arm r = closest point - crate center, n_c = -(sphere center - closest point).
			// Positions at contact are the integrated ones of this step (both move freely before it).
			std::array<float, 3> sphereAt{}, crateAt{};
			for (std::size_t axis = 0; axis < 3; ++axis) {
				sphereAt[axis] = previous.position[axis] + previous.velocity[axis] * conservationDt;
				crateAt[axis] = previousCrate.position[axis] + previousCrate.velocity[axis] * conservationDt;
			}
			const Vec local = rotate(crate.orientation, sub(toVec(sphereAt), toVec(crateAt)), true);
			Vec closest{};
			for (std::size_t axis = 0; axis < 3; ++axis) closest[axis] = (std::max)(-0.5, (std::min)(local[axis], 0.5));
			const Vec arm = rotate(crate.orientation, closest);
			const Vec toSphere = sub(sub(toVec(sphereAt), toVec(crateAt)), arm);
			result.predictedAxis = cross(arm, scale(toSphere, -1.0 / norm(toSphere)));
		}
		++S;
		const double uPrev = norm(sub(toVec(previous.velocity), toVec(previousCrate.velocity)));
		const Vec relative = sub(toVec(sphere.velocity), toVec(crate.velocity));
		Vec normalNow{};
		const double uNow = referenceNormal(sphere.position, crate, normalNow) ? norm(cross(normalNow, relative)) : norm(relative);
		cCorr += mu * (uPrev + norm(toVec(previousCrate.angularVelocity)) * crateHalf * std::sqrt(3.0)) * conservationDt * uNow;
		M = (std::max)(M, massTerm(sphere, crate));
		Lambda = (std::max)(Lambda, leverTerm(sphere, crate));
		const Totals now = totals(sphere, crate);
		const double errP = norm(sub(now.P, reference.P));
		const double errL = norm(sub(now.L, reference.L));
		const double dK = now.K - reference.K;
		tolP = 2.0 * epsilon * (S * iterations + 1) * M;
		tolL = 2.0 * epsilon * (S * (iterations + 1) + 1) * Lambda + cCorr;
		tolK = 4.0 * epsilon * (S * iterations + 1) * reference.K;
		maxP = (std::max)(maxP, errP);
		maxL = (std::max)(maxL, errL);
		maxK = (std::max)(maxK, dK);
		if (errP > tolP || errL > tolL || dK > tolK) {
			std::cout << "  step " << stepIndex << ": |dP| " << errP << " (tol " << tolP << ") |dL| " << errL << " (tol " << tolL
				<< ") dK " << dK << " (tol " << tolK << ")\n";
			result.ok = false;
		}
		const bool separated = referenceDistanceSquared(sphere.position, crate) > static_cast<double>(sphereRadius) * sphereRadius;
		if (separated || S >= cap) {
			result.separated = separated;
			result.endStep = stepIndex;
			const Totals end = now;
			if (verbose) {
				std::cout << std::setprecision(6) << "  contact step " << result.contactStep << ", end step " << stepIndex
					<< (separated ? " (separated)" : " (still touching at cap)") << '\n';
				printVec("  L before: sphere orbital ", reference.orbitalSphere); printVec(" crate orbital ", reference.orbitalCrate);
				printVec(" crate spin ", reference.spinTerm); std::cout << '\n';
				printVec("  L after:  sphere orbital ", end.orbitalSphere); printVec(" crate orbital ", end.orbitalCrate);
				printVec(" crate spin ", end.spinTerm); std::cout << '\n';
				std::cout << std::setprecision(3) << "  |dP| max " << maxP << " <= tol " << tolP << "; |dL| max " << maxL << " <= tol " << tolL
					<< " (C_corr " << cCorr << "); dK max " << maxK << " <= tol " << tolK << "; dK end " << (end.K - reference.K)
					<< " of K " << reference.K << '\n';
			}
			break;
		}
	}
	if (!started || result.endStep == 0) { result.ok = false; return result; }
	result.spin = toVec(crate.angularVelocity);
	result.crateVelocity = toVec(crate.velocity);
	if (scenario.closedForm) {
		const double d = scenario.lateral;
		const double inverseInertia = 6.0 / (crateMass * (2.0 * crateHalf) * (2.0 * crateHalf));
		const double j = (1.0 + restitution) * shotSpeed / (1.0 / sphereMass + 1.0 / crateMass + inverseInertia * d * d);
		result.closedFormSpinY = -inverseInertia * d * j; // r x n = (0, d, 0)
	}
	return result;
}

int conservation()
{
	const std::array<float, 4> identity{1.0f, 0.0f, 0.0f, 0.0f};
	const float d = 0.25f;
	const Scenario scenarios[] = {
		{"centered face", identity, 0.0f, true},
		{"off-center face +d", identity, d, true},
		{"off-center face -d", identity, -d, true},
		{"edge", identity, crateHalf + 0.1f, false},
		{"face, crate rotated 30deg about Y", axisAngle({0.0, 1.0, 0.0}, 30.0), 0.0f, false},
	};
	const float restitutions[] = {0.0f, 0.5f, 1.0f};
	for (float e : restitutions) {
		Result plus{}, minus{};
		for (const Scenario& scenario : scenarios) {
			std::cout << "scenario " << scenario.name << ", e = " << e << '\n';
			Result r = runScenario(scenario, e, false, true);
			CHECK(r.ok, scenario.name << " e=" << e << ": conservation or stepping failed");
			const double spin = norm(r.spin);
			std::cout << std::setprecision(6);
			printVec("  crate w ", r.spin); printVec(" crate v ", r.crateVelocity); std::cout << '\n';
			if (scenario.lateral == 0.0f && scenario.closedForm) {
				CHECK(spin <= 1e-6, "centered hit spins the crate: " << spin);
				const double lateral = std::hypot(r.crateVelocity[1], r.crateVelocity[2]);
				CHECK(r.crateVelocity[0] < 0.0 && lateral <= 1e-6 * std::fabs(r.crateVelocity[0]), "centered hit: crate velocity not along the normal");
			} else {
				CHECK(spin > 0.0, scenario.name << ": no spin");
				const double cosine = dot(r.spin, r.predictedAxis) / (spin * norm(r.predictedAxis));
				printVec("  predicted axis r x n_c ", r.predictedAxis);
				std::cout << " cos(angle to w) " << std::setprecision(9) << cosine << '\n';
				CHECK(cosine >= 0.9999, scenario.name << ": spin axis/sign differs from r x n_c");
			}
			if (scenario.closedForm && scenario.lateral != 0.0f) {
				const double relative = std::fabs(r.spin[1] - r.closedFormSpinY) / std::fabs(r.closedFormSpinY);
				std::cout << std::setprecision(6) << "  closed-form w_y " << r.closedFormSpinY << ", measured " << r.spin[1]
					<< ", relative error " << relative << " (<= 1e-3)\n";
				CHECK(relative <= 1e-3, scenario.name << ": spin differs from the closed form");
				CHECK(std::fabs(r.spin[0]) <= 1e-6 && std::fabs(r.spin[2]) <= 1e-6, scenario.name << ": spin off the Y axis");
				if (scenario.lateral > 0.0f) plus = r; else minus = r;
			}
			// The broadphase setting does not change crate contact (brute force either way).
			const Result again = runScenario(scenario, e, true, false);
			CHECK(again.ok && again.sphereTrace.size() == r.sphereTrace.size(), scenario.name << ": broadphase run differs");
			for (std::size_t i = 0; i < r.sphereTrace.size(); ++i) {
				CHECK(sameSphere(again.sphereTrace[i], r.sphereTrace[i]) && sameCrate(again.crateTrace[i], r.crateTrace[i]), scenario.name << ": broadphase state differs at " << i);
			}
		}
		const double mirror = std::fabs(plus.spin[1] + minus.spin[1]) / std::fabs(plus.spin[1]);
		std::cout << "  +d vs -d (e = " << e << "): w_y " << plus.spin[1] << " / " << minus.spin[1] << ", relative mismatch " << mirror << '\n';
		CHECK(plus.spin[1] * minus.spin[1] < 0.0 && mirror <= 1e-3, "-d hit is not the mirror of the +d hit");
	}
	return 0;
}

// --- 4. separating, threshold, sleep and static cases -------------------------------------------

int specialCases()
{
	const std::array<float, 4> identity{1.0f, 0.0f, 0.0f, 0.0f};
	// Separating: overlapping but moving apart -> positional correction only, no impulse.
	{
		SimulationWorld world(4, 1.0f / 64.0f, {0.0f, 0.0f, 0.0f}, 1, 1.0f, 0.0f, {}, {}, FloorConfiguration{false});
		const BodyId crateId = world.addDynamicBox(makeCrate({0.0f, 0.0f, 0.0f}, identity));
		const BodyId sphereId = world.addSphere({{0.75f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f, false, 1.0f});
		CHECK(world.step(), "separating step");
		SphereBody sphere{};
		DynamicBoxBody crate{};
		world.getSphere(sphereId, sphere);
		world.getDynamicBox(crateId, crate);
		CHECK(sphere.velocity[0] == 1.0f && crate.velocity[0] == 0.0f && crate.angularVelocity == (std::array<float, 3>{0, 0, 0}),
			"separating contact changed velocities");
		CHECK(crate.position[0] < 0.0f, "separating contact: no positional correction");
		std::cout << "separating: velocities unchanged, crate corrected to x = " << crate.position[0] << '\n';
	}
	// Bounce threshold: approach speed 4 m/s, restitution 1. Threshold 5 -> e_eff 0 (common
	// normal speed); threshold 3 -> e_eff 1 (elastic, centered: v_s' = (m_s - m_c)/(m_s + m_c) v).
	for (float threshold : {5.0f, 3.0f}) {
		SimulationWorld world(4, 1.0f / 60.0f, {0.0f, 0.0f, 0.0f}, 1, 1.0f, threshold, {}, {}, FloorConfiguration{false});
		const BodyId crateId = world.addDynamicBox(makeCrate({0.0f, 0.0f, 0.0f}, identity));
		const BodyId sphereId = world.addSphere({{1.0f, 0.0f, 0.0f}, {-4.0f, 0.0f, 0.0f}, 0.2f, false, 1.0f});
		SphereBody sphere{};
		DynamicBoxBody crate{};
		for (int i = 0; i < 30; ++i) {
			CHECK(world.step(), "threshold step");
			world.getSphere(sphereId, sphere);
			if (sphere.velocity[0] != -4.0f) break;
		}
		world.getDynamicBox(crateId, crate);
		const double expectedSphere = threshold > 4.0f ? -4.0 / 3.0 : -4.0 * (1.0 - 2.0) / 3.0;
		const double expectedCrate = threshold > 4.0f ? -4.0 / 3.0 : -8.0 / 3.0;
		std::cout << "threshold " << threshold << ": sphere v " << sphere.velocity[0] << " (expected " << expectedSphere << "), crate v "
			<< crate.velocity[0] << " (expected " << expectedCrate << ")\n";
		CHECK(std::fabs(sphere.velocity[0] - expectedSphere) <= 1e-5 && std::fabs(crate.velocity[0] - expectedCrate) <= 1e-5,
			"bounce threshold behaviour");
	}
	// Sleeping sphere touched by a moving crate wakes and is pushed.
	{
		SleepConfiguration sleep{true, 0.01f, 1};
		SimulationWorld world(4, 1.0f / 60.0f, {0.0f, 0.0f, 0.0f}, 1, 0.5f, 0.0f, sleep, {}, FloorConfiguration{false});
		const BodyId sphereId = world.addSphere({{2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.25f, false, 1.0f});
		CHECK(world.step(), "sleep step");
		bool sleeping = false;
		CHECK(world.isSphereSleeping(sphereId, sleeping) && sleeping, "sphere did not fall asleep");
		const BodyId crateId = world.addDynamicBox(makeCrate({0.0f, 0.0f, 0.0f}, identity, {2.0f, 0.0f, 0.0f}));
		CHECK(crateId != invalidBodyId, "add crate");
		int wokeAt = -1;
		for (int i = 0; i < 60 && wokeAt < 0; ++i) {
			CHECK(world.step(), "sleep wake step");
			world.isSphereSleeping(sphereId, sleeping);
			if (!sleeping) wokeAt = i;
		}
		SphereBody sphere{};
		world.getSphere(sphereId, sphere);
		std::cout << "sleeping sphere woke after " << wokeAt + 1 << " crate steps, v = " << sphere.velocity[0] << '\n';
		CHECK(wokeAt >= 0 && sphere.velocity[0] > 0.0f, "sleeping sphere was not woken and pushed by the crate");
	}
	// Static sphere acts as infinite mass: the crate reflects (e = 1), the sphere is unchanged.
	{
		SimulationWorld world(4, 1.0f / 60.0f, {0.0f, 0.0f, 0.0f}, 1, 1.0f, 0.0f, {}, {}, FloorConfiguration{false});
		const SphereBody fixed{{2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.25f, true, 1.0f};
		const BodyId sphereId = world.addSphere(fixed);
		const BodyId crateId = world.addDynamicBox(makeCrate({0.0f, 0.0f, 0.0f}, identity, {2.0f, 0.0f, 0.0f}));
		DynamicBoxBody crate{};
		SphereBody sphere{};
		for (int i = 0; i < 60; ++i) {
			CHECK(world.step(), "static step");
			world.getDynamicBox(crateId, crate);
			if (crate.velocity[0] != 2.0f) break;
		}
		world.getSphere(sphereId, sphere);
		std::cout << "static sphere: crate v " << crate.velocity[0] << ", w |" << norm(toVec(crate.angularVelocity)) << "|\n";
		CHECK(std::fabs(crate.velocity[0] + 2.0f) <= 1e-6 && norm(toVec(crate.angularVelocity)) <= 1e-6, "crate did not reflect off the static sphere");
		CHECK(sameSphere(sphere, fixed), "static sphere changed");
	}
	return 0;
}

}

int main()
{
	if (detectionBoundary() != 0) return 1;
	if (centerInside() != 0) return 1;
	if (conservation() != 0) return 1;
	if (specialCases() != 0) return 1;
	std::cout << "test_simulation_sphere_crate_contact: PASS\n";
	return 0;
}
