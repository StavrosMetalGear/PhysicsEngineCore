#include "experimental/SimulationWorld.h"
#include "physics/AABB.h"
#include "physics/Sphere.h"

#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

// Phase 17 collision closure (P17C-001). For each fixture, one world step applies contact
// response if and only if the include/physics helper (Sphere::intersects for sphere-sphere,
// intersects_aabb_sphere for sphere-box) reports overlap for the same post-integration
// positions. Gravity is zero and the moving sphere has a tiny approaching velocity whose
// per-step displacement rounds away, so post-integration positions equal the initial ones and
// classification shows only as a velocity change. The test also asserts the helpers' own
// answers, documenting the boundary: exactly touching counts as overlap (<=).

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr float tinySpeed = 1e-9f;

enum class Step { Touching, Closer, Farther };

const char* stepName(Step step)
{
	return step == Step::Touching ? "touching" : (step == Step::Closer ? "one float step closer" : "one float step farther");
}

// Approaching speed component: opposite to `direction`, and +0.0f (never -0.0f) on axes where
// `direction` is zero, because integration adds 0 * dt and would turn -0.0f into +0.0f.
float toward(float direction)
{
	return direction > 0.0f ? -tinySpeed : (direction < 0.0f ? tinySpeed : 0.0f);
}

bool sameBits(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
	return std::memcmp(a.data(), b.data(), sizeof(float) * 3) == 0;
}

// Same float expressions as SimulationWorld::advance with zero gravity and the floor far away.
std::array<float, 3> integrated(const std::array<float, 3>& position, const std::array<float, 3>& velocity)
{
	std::array<float, 3> next = position;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const float v = velocity[axis] + 0.0f * dt;
		next[axis] += v * dt;
	}
	return next;
}

std::array<float, 3> integratedVelocity(std::array<float, 3> velocity)
{
	for (float& v : velocity) v += 0.0f * dt;
	return velocity;
}

// Moves `point` by one float step per axis toward (closer) or away from (farther) the reference,
// on every axis where `offset` (point minus reference contact) is nonzero.
std::array<float, 3> nudge(std::array<float, 3> point, const std::array<float, 3>& offset, Step step)
{
	if (step == Step::Touching) return point;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		if (offset[axis] == 0.0f) continue;
		const bool away = step == Step::Farther;
		const float direction = (offset[axis] > 0.0f) == away ? INFINITY : -INFINITY;
		point[axis] = std::nextafter(point[axis], direction);
	}
	return point;
}

struct PairFixture {
	const char* name;
	std::array<float, 3> staticCenter;
	float staticRadius;
	std::array<float, 3> offset; // moving center minus static center; |offset| == radius sum exactly
	float movingRadius;
};

struct BoxFixture {
	const char* name;
	std::array<float, 3> minimum;
	std::array<float, 3> maximum;
	std::array<float, 3> center;
	float radius;
	std::array<float, 3> offset; // center minus closest box point; zero when the center is inside
	std::array<float, 3> velocityDirection; // used when offset is zero
	bool nudgeable;
};

struct Configuration {
	const char* name;
	BroadphaseConfiguration broadphase;
};

const Configuration configurations[] = {{"brute force", {false}}, {"broadphase", {true}}};

// Returns 0 on success; prints and returns 1 on failure.
int runPair(const PairFixture& fixture, Step step, bool staticFirst, bool expectedHelper)
{
	std::array<float, 3> exact{};
	for (std::size_t axis = 0; axis < 3; ++axis) exact[axis] = fixture.staticCenter[axis] + fixture.offset[axis];
	const std::array<float, 3> moving = nudge(exact, fixture.offset, step);
	std::array<float, 3> velocity{};
	for (std::size_t axis = 0; axis < 3; ++axis) velocity[axis] = toward(fixture.offset[axis]);
	const std::string label = std::string(fixture.name) + " (" + stepName(step) + ", " +
		(staticFirst ? "static first" : "moving first") + ")";

	const std::array<float, 3> post = integrated(moving, velocity);
	CHECK(sameBits(post, moving) && sameBits(integratedVelocity(velocity), velocity),
		label << ": test setup: displacement must round away and velocity bits stay unchanged");

	const Sphere helperStatic{fixture.staticCenter, fixture.staticRadius};
	const Sphere helperMoving{post, fixture.movingRadius};
	const bool helper = helperStatic.intersects(helperMoving);
	CHECK(helper == helperMoving.intersects(helperStatic), label << ": Sphere::intersects is symmetric");
	CHECK(helper == expectedHelper, label << ": Sphere::intersects answer " << helper << ", expected " << expectedHelper);

	for (const Configuration& configuration : configurations) {
		SimulationWorld world(2, dt, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, configuration.broadphase);
		const SphereBody fixed{fixture.staticCenter, {0.0f, 0.0f, 0.0f}, fixture.staticRadius, true};
		const SphereBody mover{moving, velocity, fixture.movingRadius};
		BodyId movingId = invalidBodyId;
		if (staticFirst) {
			CHECK(world.addSphere(fixed) != invalidBodyId, label << ": add static");
			movingId = world.addSphere(mover);
		} else {
			movingId = world.addSphere(mover);
			CHECK(world.addSphere(fixed) != invalidBodyId, label << ": add static");
		}
		CHECK(movingId != invalidBodyId, label << ": add moving");
		CHECK(world.step(), label << ": step");
		SphereBody after{};
		CHECK(world.getSphere(movingId, after), label << ": get moving");
		const bool responded = !sameBits(after.velocity, velocity);
		if (!responded) CHECK(sameBits(after.position, moving), label << ": no response leaves the position unchanged");
		CHECK(responded == helper, label << " [" << configuration.name << "]: world response " << responded <<
			" but helper reports " << helper);
	}
	return 0;
}

int runBox(const BoxFixture& fixture, Step step, bool expectedHelper)
{
	const std::array<float, 3> center = nudge(fixture.center, fixture.offset, step);
	std::array<float, 3> velocity{};
	for (std::size_t axis = 0; axis < 3; ++axis) {
		velocity[axis] = fixture.nudgeable ? toward(fixture.offset[axis]) : toward(-fixture.velocityDirection[axis]);
	}
	const std::string label = std::string(fixture.name) + " (" + stepName(step) + ")";

	const std::array<float, 3> post = integrated(center, velocity);
	CHECK(sameBits(post, center) && sameBits(integratedVelocity(velocity), velocity),
		label << ": test setup: displacement must round away and velocity bits stay unchanged");

	const bool helper = intersects_aabb_sphere(AABB{fixture.minimum, fixture.maximum}, Sphere{post, fixture.radius});
	CHECK(helper == expectedHelper, label << ": intersects_aabb_sphere answer " << helper << ", expected " << expectedHelper);

	for (const Configuration& configuration : configurations) {
		SimulationWorld world(2, dt, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, configuration.broadphase);
		CHECK(world.addStaticBox({fixture.minimum, fixture.maximum}) != invalidBodyId, label << ": add box");
		const BodyId id = world.addSphere({center, velocity, fixture.radius});
		CHECK(id != invalidBodyId, label << ": add sphere");
		CHECK(world.step(), label << ": step");
		SphereBody after{};
		CHECK(world.getSphere(id, after), label << ": get sphere");
		const bool responded = !sameBits(after.velocity, velocity);
		if (!responded) CHECK(sameBits(after.position, center), label << ": no response leaves the position unchanged");
		CHECK(responded == helper, label << " [" << configuration.name << "]: world response " << responded <<
			" but helper reports " << helper);
	}
	return 0;
}

}

int main()
{
	// Offsets are exact in float and their lengths are exact radius sums:
	// (2,3,6) has length 7 and (3,4,0) has length 5.
	const PairFixture pairs[] = {
		{"sphere-sphere +x", {3.0f, 5.0f, 7.0f}, 0.5f, {0.75f, 0.0f, 0.0f}, 0.25f},
		{"sphere-sphere -x", {3.0f, 5.0f, 7.0f}, 0.5f, {-0.75f, 0.0f, 0.0f}, 0.25f},
		{"sphere-sphere +y", {3.0f, 5.0f, 7.0f}, 0.5f, {0.0f, 0.75f, 0.0f}, 0.25f},
		{"sphere-sphere -y", {3.0f, 5.0f, 7.0f}, 0.5f, {0.0f, -0.75f, 0.0f}, 0.25f},
		{"sphere-sphere +z", {3.0f, 5.0f, 7.0f}, 0.5f, {0.0f, 0.0f, 0.75f}, 0.25f},
		{"sphere-sphere -z", {3.0f, 5.0f, 7.0f}, 0.5f, {0.0f, 0.0f, -0.75f}, 0.25f},
		{"sphere-sphere planar diagonal", {3.0f, 5.0f, 7.0f}, 0.5f, {0.375f, -0.5f, 0.0f}, 0.125f},
		{"sphere-sphere 3D diagonal", {3.0f, 5.0f, 7.0f}, 0.5f, {0.25f, 0.375f, 0.75f}, 0.375f},
		{"sphere-sphere mixed radii axis", {3.0f, 5.0f, 7.0f}, 1.5f, {-1.5625f, 0.0f, 0.0f}, 0.0625f},
		{"sphere-sphere mixed radii diagonal", {3.0f, 5.0f, 7.0f}, 1.5f, {0.9375f, 1.25f, 0.0f}, 0.0625f},
		{"sphere-sphere near 1e5 axis", {100000.0f, 100000.0f, -100000.0f}, 0.5f, {0.0f, 0.0f, 0.75f}, 0.25f},
		{"sphere-sphere near 1e5 diagonal", {100000.0f, 100000.0f, -100000.0f}, 0.5f, {-0.25f, 0.375f, -0.75f}, 0.375f},
	};
	int pairCases = 0;
	for (const PairFixture& fixture : pairs) {
		for (bool staticFirst : {true, false}) {
			if (runPair(fixture, Step::Touching, staticFirst, true) != 0) return 1;
			if (runPair(fixture, Step::Closer, staticFirst, true) != 0) return 1;
			if (runPair(fixture, Step::Farther, staticFirst, false) != 0) return 1;
			pairCases += 3;
		}
	}

	const std::array<float, 3> low{2.0f, 4.0f, 6.0f};
	const std::array<float, 3> high{3.0f, 5.0f, 7.0f};
	const std::array<float, 3> farLow{100000.0f, 100000.0f, 100000.0f};
	const std::array<float, 3> farHigh{100002.0f, 100002.0f, 100002.0f};
	const BoxFixture boxes[] = {
		{"sphere-box face +x", low, high, {3.5f, 4.5f, 6.5f}, 0.5f, {0.5f, 0.0f, 0.0f}, {}, true},
		{"sphere-box face -y", low, high, {2.5f, 3.75f, 6.5f}, 0.25f, {0.0f, -0.25f, 0.0f}, {}, true},
		{"sphere-box face +z", low, high, {2.25f, 4.75f, 7.125f}, 0.125f, {0.0f, 0.0f, 0.125f}, {}, true},
		{"sphere-box edge (+x,+y)", low, high, {3.375f, 5.5f, 6.5f}, 0.625f, {0.375f, 0.5f, 0.0f}, {}, true},
		{"sphere-box edge (-y,-z)", low, high, {2.5f, 3.625f, 5.5f}, 0.625f, {0.0f, -0.375f, -0.5f}, {}, true},
		{"sphere-box corner max", low, high, {3.25f, 5.375f, 7.75f}, 0.875f, {0.25f, 0.375f, 0.75f}, {}, true},
		{"sphere-box corner min", low, high, {1.75f, 3.625f, 5.25f}, 0.875f, {-0.25f, -0.375f, -0.75f}, {}, true},
		{"sphere-box near 1e5 face", farLow, farHigh, {99999.5f, 100001.0f, 100001.0f}, 0.5f, {-0.5f, 0.0f, 0.0f}, {}, true},
		{"sphere-box near 1e5 corner", farLow, farHigh, {100002.25f, 100002.375f, 100002.75f}, 0.875f, {0.25f, 0.375f, 0.75f}, {}, true},
	};
	int boxCases = 0;
	for (const BoxFixture& fixture : boxes) {
		if (runBox(fixture, Step::Touching, true) != 0) return 1;
		if (runBox(fixture, Step::Closer, true) != 0) return 1;
		if (runBox(fixture, Step::Farther, false) != 0) return 1;
		boxCases += 3;
	}

	// Center inside the box, and center exactly on a face: the helper's per-axis distance is zero.
	const BoxFixture inside[] = {
		{"sphere-box center inside", low, high, {2.75f, 4.5f, 6.5f}, 0.25f, {}, {-1.0f, 0.0f, 0.0f}, false},
		{"sphere-box center on face", low, high, {3.0f, 4.5f, 6.5f}, 0.25f, {}, {-1.0f, 0.0f, 0.0f}, false},
		{"sphere-box center inside near 1e5", farLow, farHigh, {100001.0f, 100001.0f, 100001.75f}, 0.25f, {}, {0.0f, 0.0f, -1.0f}, false},
	};
	for (const BoxFixture& fixture : inside) {
		if (runBox(fixture, Step::Touching, true) != 0) return 1;
		++boxCases;
	}

	std::cout << "collision parity: " << pairCases << " sphere-sphere and " << boxCases <<
		" sphere-box cases, each in brute force and broadphase worlds\n";
	return 0;
}
