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
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius &&
		a.isStatic == b.isStatic && a.mass == b.mass;
}

int main()
{
	SimulationWorld validation(4, 0.125f, {0.0f, 0.0f, 0.0f});
	SphereBody body{{0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
	CHECK(body.mass == 1.0f, "default mass is one kilogram");
	for (float invalid : {0.0f, -1.0f, std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()}) {
		body.mass = invalid;
		CHECK(validation.addSphere(body) == invalidBodyId && validation.bodyCount() == 0, "invalid mass rejected");
		body.isStatic = true;
		CHECK(validation.addSphere(body) == invalidBodyId && validation.bodyCount() == 0, "invalid static mass rejected");
		body.isStatic = false;
	}
	body.mass = 4.0f;
	const BodyId id = validation.addSphere(body);
	CHECK(id == 1 && validation.applySphereImpulse(id, {8.0f, 4.0f, -4.0f}), "valid body and impulse");
	SphereBody observed{};
	CHECK(validation.getSphere(id, observed) && observed.mass == 4.0f && observed.velocity[0] == 2.0f &&
		observed.velocity[1] == 1.0f && observed.velocity[2] == -1.0f && validation.stepCount() == 0,
		"impulse divided by mass and immediately visible");
	SphereSnapshot snapshot{};
	std::size_t count = 0;
	CHECK(validation.copySpheres(&snapshot, 1, count) && count == 1 && snapshot.body.mass == 4.0f,
		"snapshot includes mass");

	const float minimum = std::numeric_limits<float>::min();
	const float maximum = std::numeric_limits<float>::max();
	const SphereBody tiny{{10.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, false, minimum};
	const BodyId tinyId = validation.addSphere(tiny);
	CHECK(tinyId != invalidBodyId && !validation.applySphereImpulse(tinyId, {1.0f, maximum, 1.0f}) &&
		validation.getSphere(tinyId, observed) && sameBody(observed, tiny), "impulse overflow is atomic");

	const SphereBody light{{-0.125f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f, false, 1.0f};
	const SphereBody heavy{{0.875f, 3.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 0.5f, false, 3.0f};
	for (bool reverse : {false, true}) {
		SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f});
		const BodyId a = world.addSphere(reverse ? heavy : light);
		const BodyId b = world.addSphere(reverse ? light : heavy);
		CHECK(a != invalidBodyId && b != invalidBodyId && world.step(), "unequal mass collision");
		SphereBody l{}, h{};
		CHECK(world.getSphere(reverse ? b : a, l) && world.getSphere(reverse ? a : b, h), "collision bodies accessible");
		CHECK(near(l.position[0], -0.1875) && near(h.position[0], 0.8125) &&
			near(l.velocity[0], -0.5) && near(h.velocity[0], -0.5), "mass weighted separation and inelastic velocity");
		CHECK(near(l.mass * l.velocity[0] + h.mass * h.velocity[0], -2.0), "linear momentum conserved");
	}
	const SphereBody fixed{{0.875f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true, 3.0f};
	for (bool reverse : {false, true}) {
		SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f});
		const BodyId a = world.addSphere(reverse ? fixed : light);
		const BodyId b = world.addSphere(reverse ? light : fixed);
		CHECK(a != invalidBodyId && b != invalidBodyId && world.step(), "static collision");
		SphereBody dynamic{}, stationary{};
		CHECK(world.getSphere(reverse ? b : a, dynamic) && world.getSphere(reverse ? a : b, stationary) &&
			near(dynamic.position[0], -0.125) && near(dynamic.velocity[0], 0.0) && sameBody(stationary, fixed),
			"static mass does not affect infinite-mass response");
	}

	SimulationWorld gravity(2, 0.125f, {0.0f, -8.0f, 0.0f});
	const BodyId g1 = gravity.addSphere({{0.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, false, 1.0f});
	const BodyId g2 = gravity.addSphere({{5.0f, 5.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, false, 8.0f});
	SphereBody gLight{}, gHeavy{};
	CHECK(g1 != invalidBodyId && g2 != invalidBodyId && gravity.step() && gravity.getSphere(g1, gLight) &&
		gravity.getSphere(g2, gHeavy) && gLight.position[1] == gHeavy.position[1] &&
		gLight.velocity[1] == -1.0f && gHeavy.velocity[1] == -1.0f, "gravity acceleration independent of mass");

	SimulationWorld extreme(2, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId e1 = extreme.addSphere({{0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, false, minimum});
	const BodyId e2 = extreme.addSphere({{0.5f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, false, maximum});
	CHECK(e1 != invalidBodyId && e2 != invalidBodyId && extreme.step() && extreme.getSphere(e1, observed) &&
		near(observed.position[0], -0.5), "extreme mass ratio uses finite intermediates");
	std::cout << "Simulation mass checks passed.\n";
	return 0;
}
