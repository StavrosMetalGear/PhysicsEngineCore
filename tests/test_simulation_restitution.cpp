#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool near(float actual, double expected)
{
	return std::fabs(static_cast<double>(actual) - expected) < 1.0e-5;
}

static bool sameBody(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius &&
		a.isStatic == b.isStatic && a.mass == b.mass;
}

int main()
{
	for (float invalid : {-0.1f, 1.1f, std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()}) {
		bool rejected = false;
		try { SimulationWorld world(1, 0.125f, {0.0f, 0.0f, 0.0f}, 1, invalid); }
		catch (const std::invalid_argument&) { rejected = true; }
		CHECK(rejected, "invalid restitution rejected");
	}
	SimulationWorld defaultWorld(0, 0.125f, {0.0f, 0.0f, 0.0f});
	CHECK(defaultWorld.configuration().restitution == 0.0f, "default restitution is zero");
	SimulationWorld configured(0, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f);
	WorldConfiguration configuration = configured.configuration();
	CHECK(configuration.restitution == 1.0f, "configuration includes restitution");
	configuration.restitution = 0.0f;
	CHECK(configured.configuration().restitution == 1.0f, "configuration is a detached copy");

	const SphereBody light{{-0.125f, 3.0f, 0.0f}, {1.0f, 0.0f, 2.0f}, 0.5f, false, 1.0f};
	const SphereBody heavy{{0.875f, 3.0f, 0.0f}, {-1.0f, 0.0f, 2.0f}, 0.5f, false, 3.0f};
	for (float coefficient : {0.0f, 0.5f, 1.0f}) {
		for (bool reverse : {false, true}) {
			SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f}, 1, coefficient);
			const BodyId a = world.addSphere(reverse ? heavy : light);
			const BodyId b = world.addSphere(reverse ? light : heavy);
			CHECK(a != invalidBodyId && b != invalidBodyId && world.step(), "dynamic impact steps");
			SphereBody l{}, h{};
			CHECK(world.getSphere(reverse ? b : a, l) && world.getSphere(reverse ? a : b, h), "dynamic impact bodies");
			CHECK(near(l.velocity[0], -0.5 - 1.5 * coefficient) &&
				near(h.velocity[0], -0.5 + 0.5 * coefficient) && l.velocity[2] == 2.0f && h.velocity[2] == 2.0f,
				"mass-weighted bounce and tangential velocity");
			CHECK(near(l.mass * l.velocity[0] + h.mass * h.velocity[0], -2.0) &&
				near(h.velocity[0] - l.velocity[0], 2.0 * coefficient), "momentum and relative restitution");
		}
	}
	const SphereBody wall{{0.875f, 3.0f, 0.25f}, {0.0f, 0.0f, 0.0f}, 0.5f, true, 5.0f};
	for (bool reverse : {false, true}) {
		SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 0.5f);
		const BodyId a = world.addSphere(reverse ? wall : light);
		const BodyId b = world.addSphere(reverse ? light : wall);
		SphereBody mover{}, stationary{};
		CHECK(a != invalidBodyId && b != invalidBodyId && world.step() &&
			world.getSphere(reverse ? b : a, mover) && world.getSphere(reverse ? a : b, stationary) &&
			near(mover.velocity[0], -0.5) && mover.velocity[2] == 2.0f && sameBody(stationary, wall),
			"bounce against static body in either order");
	}
	SimulationWorld floor(1, 0.125f, {0.0f, 0.0f, 0.0f}, 4, 0.5f);
	const BodyId falling = floor.addSphere({{0.0f, 1.0f, 0.0f}, {1.0f, -4.0f, 2.0f}, 0.5f});
	SphereBody observed{};
	CHECK(falling != invalidBodyId && floor.step() && floor.getSphere(falling, observed) &&
		observed.position[1] == 0.5f && observed.velocity[1] == 2.0f && observed.velocity[0] == 1.0f &&
		observed.velocity[2] == 2.0f, "floor bounce occurs once across contact passes");
	CHECK(floor.step() && floor.getSphere(falling, observed) && observed.position[1] == 0.75f &&
		observed.velocity[1] == 2.0f, "upward floor velocity preserved");
	SimulationWorld resting(1, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f);
	const BodyId rising = resting.addSphere({{0.0f, 0.25f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.5f});
	CHECK(rising != invalidBodyId && resting.step() && resting.getSphere(rising, observed) &&
		observed.position[1] == 0.5f && observed.velocity[1] == 1.0f, "separating floor velocity preserved");

	const float maximum = std::numeric_limits<float>::max();
	SimulationWorld overflow(2, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f);
	const SphereBody fast{{0.0f, 3.0f, 0.0f}, {maximum, 0.0f, 0.0f}, 0.5f};
	const SphereBody wallAtImpact{{maximum * 0.125f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
	const BodyId fastId = overflow.addSphere(fast);
	const BodyId wallId = overflow.addSphere(wallAtImpact);
	CHECK(fastId != invalidBodyId && wallId != invalidBodyId, "overflow fixture added");
	CHECK(overflow.step(), "finite elastic reflection is representable");
	CHECK(overflow.getSphere(fastId, observed) && observed.velocity[0] == -maximum,
		"elastic reflection preserves extreme finite speed");

	SimulationWorld rollback(2, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f);
	const SphereBody fastLight{{-maximum * 0.125f, 3.0f, 0.0f}, {maximum, 0.0f, 0.0f}, 0.5f, false, 1.0f};
	const SphereBody fastHeavy{{maximum * 0.125f, 3.0f, 0.0f}, {-maximum, 0.0f, 0.0f}, 0.5f, false, 3.0f};
	const BodyId lightId = rollback.addSphere(fastLight);
	const BodyId heavyId = rollback.addSphere(fastHeavy);
	SphereBody other{};
	CHECK(lightId != invalidBodyId && heavyId != invalidBodyId && !rollback.step() && rollback.stepCount() == 0 &&
		rollback.getSphere(lightId, observed) && sameBody(observed, fastLight) &&
		rollback.getSphere(heavyId, other) && sameBody(other, fastHeavy), "unrepresentable bounce rolls back step");
	std::cout << "Simulation restitution checks passed.\n";
	return 0;
}
