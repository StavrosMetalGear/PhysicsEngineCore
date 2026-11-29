#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool near(float actual, double expected)
{
	return std::fabs(static_cast<double>(actual) - expected) < 1.0e-5;
}

static bool sameBody(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius && a.isStatic == b.isStatic &&
		a.mass == b.mass;
}

int main()
{
	const SphereBody first{{-0.25f, 2.875f, -0.375f}, {2.0f, 1.0f, 3.0f}, 0.75f};
	const SphereBody second{{0.875f, 4.125f, -0.375f}, {-1.0f, -1.0f, 3.0f}, 0.75f};
	for (bool reverse : {false, true}) {
		SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f});
		const BodyId a = world.addSphere(reverse ? second : first);
		const BodyId b = world.addSphere(reverse ? first : second);
		CHECK(a != invalidBodyId && b != invalidBodyId && world.step(), "dynamic oblique step");
		SphereBody observedFirst{}, observedSecond{};
		CHECK(world.getSphere(reverse ? b : a, observedFirst) && world.getSphere(reverse ? a : b, observedSecond),
			"dynamic bodies accessible");
		CHECK(near(observedFirst.position[0], -0.075) && near(observedFirst.position[1], 2.9) &&
			near(observedSecond.position[0], 0.825) && near(observedSecond.position[1], 4.1),
			"equal masses split oblique penetration");
		CHECK(near(observedFirst.velocity[0], 0.98) && near(observedFirst.velocity[1], -0.36) &&
			near(observedSecond.velocity[0], 0.02) && near(observedSecond.velocity[1], 0.36) &&
			near(observedFirst.velocity[2], 3.0) && near(observedSecond.velocity[2], 3.0),
			"inelastic normal response preserves tangential velocity");
		CHECK(near(observedFirst.velocity[0] + observedSecond.velocity[0], 1.0) &&
			near(observedFirst.velocity[1] + observedSecond.velocity[1], 0.0), "dynamic contact conserves momentum");
	}

	const SphereBody fixed{{0.75f, 4.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.75f, true};
	for (bool reverse : {false, true}) {
		SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f});
		const BodyId a = world.addSphere(reverse ? fixed : first);
		const BodyId b = world.addSphere(reverse ? first : fixed);
		CHECK(a != invalidBodyId && b != invalidBodyId && world.step(), "static oblique step");
		SphereBody dynamic{}, stationary{};
		CHECK(world.getSphere(reverse ? b : a, dynamic) && world.getSphere(reverse ? a : b, stationary),
			"static contact bodies accessible");
		CHECK(sameBody(stationary, fixed) && near(dynamic.position[0], -0.15) && near(dynamic.position[1], 2.8) &&
			near(dynamic.velocity[0], 0.8) && near(dynamic.velocity[1], -0.6) && near(dynamic.velocity[2], 3.0),
			"static obstacle removes only approaching normal velocity");
	}

	SimulationWorld rollback(4, 0.125f, {0.0f, 0.0f, 0.0f});
	const float maximum = std::numeric_limits<float>::max();
	const SphereBody huge{{maximum, maximum, 0.0f}, {0.0f, 0.0f, 0.0f}, maximum};
	const BodyId firstId = rollback.addSphere(first);
	const BodyId secondId = rollback.addSphere(second);
	const BodyId hugeFirst = rollback.addSphere(huge);
	const BodyId hugeSecond = rollback.addSphere(huge);
	CHECK(firstId != invalidBodyId && secondId != invalidBodyId && hugeFirst != invalidBodyId && hugeSecond != invalidBodyId,
		"rollback bodies added");
	CHECK(!rollback.step() && rollback.stepCount() == 0, "later contact overflow fails step");
	SphereBody state{};
	CHECK(rollback.getSphere(firstId, state) && sameBody(state, first) &&
		rollback.getSphere(secondId, state) && sameBody(state, second) &&
		rollback.getSphere(hugeFirst, state) && sameBody(state, huge) &&
		rollback.getSphere(hugeSecond, state) && sameBody(state, huge), "later failure rolls back earlier contact and integration");
	CHECK(rollback.removeSphere(hugeFirst) && rollback.removeSphere(hugeSecond) && rollback.step() &&
		rollback.stepCount() == 1 && rollback.getSphere(firstId, state) && near(state.position[0], -0.075),
		"world can step after removing invalidating bodies");
	std::cout << "Simulation contact checks passed.\n";
	return 0;
}
