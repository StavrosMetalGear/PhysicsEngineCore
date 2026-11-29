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

int main()
{
	for (float invalid : {-1.0f, std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN()}) {
		bool rejected = false;
		try { SimulationWorld world(1, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f, invalid); }
		catch (const std::invalid_argument&) { rejected = true; }
		CHECK(rejected, "invalid threshold rejected");
	}
	SimulationWorld defaults(0, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f);
	CHECK(defaults.configuration().bounceThreshold == 0.0f, "default threshold is zero");
	SimulationWorld configured(0, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f, 2.0f);
	WorldConfiguration config = configured.configuration();
	CHECK(config.bounceThreshold == 2.0f, "threshold included in configuration");
	config.bounceThreshold = 0.0f;
	CHECK(configured.configuration().bounceThreshold == 2.0f, "configuration copy is detached");

	for (float speed : {1.0f, 2.0f, 3.0f}) {
		SimulationWorld floor(1, 0.125f, {0.0f, 0.0f, 0.0f}, 4, 0.5f, 2.0f);
		const BodyId id = floor.addSphere({{0.0f, 0.5f + speed * 0.125f, 0.0f},
			{1.0f, -speed, 2.0f}, 0.5f});
		SphereBody observed{};
		CHECK(id != invalidBodyId && floor.step() && floor.getSphere(id, observed) && observed.position[1] == 0.5f &&
			near(observed.velocity[1], speed < 2.0f ? 0.0 : speed * 0.5) &&
			observed.velocity[0] == 1.0f && observed.velocity[2] == 2.0f, "floor speed threshold and tangential velocity");
	}
	SimulationWorld gravity(1, 0.125f, {0.0f, -8.0f, 0.0f}, 4, 1.0f, 2.0f);
	const BodyId resting = gravity.addSphere({{0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	SphereBody observed{};
	for (int tick = 0; tick < 8; ++tick) {
		CHECK(resting != invalidBodyId && gravity.step() && gravity.getSphere(resting, observed) &&
			observed.position[1] == 0.5f && observed.velocity[1] == 0.0f,
			"sub-threshold floor impacts remain resting under gravity");
	}

	for (float speed : {1.0f, 2.0f, 3.0f}) {
		for (bool reverse : {false, true}) {
			SimulationWorld world(2, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 0.5f, 2.0f);
			const SphereBody mover{{-1.0f - speed * 0.125f, 3.0f, 0.0f}, {speed, 0.0f, 2.0f}, 0.5f};
			const SphereBody wall{{0.0f, 3.0f, 0.25f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
			const BodyId a = world.addSphere(reverse ? wall : mover);
			const BodyId b = world.addSphere(reverse ? mover : wall);
			CHECK(a != invalidBodyId && b != invalidBodyId && world.step() &&
				world.getSphere(reverse ? b : a, observed) &&
				near(observed.velocity[0], speed < 2.0f ? 0.0 : -speed * 0.5) && observed.velocity[2] == 2.0f,
				"static contact threshold in both insertion orders");
		}
	}
	SimulationWorld unequal(2, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 1.0f, 2.0f);
	const BodyId light = unequal.addSphere({{-0.0625f, 3.0f, 0.0f}, {0.5f, 0.0f, 0.0f}, 0.5f, false, 1.0f});
	const BodyId heavy = unequal.addSphere({{1.0625f, 3.0f, 0.0f}, {-0.5f, 0.0f, 0.0f}, 0.5f, false, 3.0f});
	SphereBody other{};
	CHECK(light != invalidBodyId && heavy != invalidBodyId && unequal.step() && unequal.getSphere(light, observed) &&
		unequal.getSphere(heavy, other) && near(observed.velocity[0], -0.25) && near(other.velocity[0], -0.25),
		"sub-threshold dynamic impact conserves momentum without bounce");
	std::cout << "Simulation bounce threshold checks passed.\n";
	return 0;
}
