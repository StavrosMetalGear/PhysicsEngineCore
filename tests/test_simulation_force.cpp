#include "experimental/SimulationWorld.h"

#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool sameBody(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius &&
		a.isStatic == b.isStatic && a.mass == b.mass;
}

int main()
{
	SimulationWorld world(3, 0.125f, {0.0f, -8.0f, 0.0f});
	const SphereBody initial{{0.0f, 5.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f, false, 2.0f};
	const SphereBody stationary{{10.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
	const BodyId player = world.addSphere(initial);
	const BodyId fixed = world.addSphere(stationary);
	CHECK(player != invalidBodyId && fixed != invalidBodyId, "bodies added");
	CHECK(world.applySphereForceForStep(player, {16.0f, 16.0f, -16.0f}), "force accepted");
	SphereBody observed{};
	CHECK(world.getSphere(player, observed) && observed.position == initial.position &&
		observed.velocity == (std::array<float, 3>{2.0f, 1.0f, -1.0f}) && observed.mass == 2.0f &&
		world.stepCount() == 0, "force changes velocity immediately without moving or stepping");
	CHECK(world.applySphereForceForStep(player, {16.0f, 0.0f, 0.0f}) && world.step() &&
		world.getSphere(player, observed) && observed.position == (std::array<float, 3>{0.375f, 5.0f, -0.125f}) &&
		observed.velocity == (std::array<float, 3>{3.0f, 0.0f, -1.0f}), "forces accumulate and gravity is applied on step");
	CHECK(world.step() && world.getSphere(player, observed) && observed.velocity[0] == 3.0f &&
		observed.velocity[1] == -1.0f && world.stepCount() == 2, "force is not automatically repeated");
	const SphereBody before = observed;
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float infinity = std::numeric_limits<float>::infinity();
	CHECK(!world.applySphereForceForStep(invalidBodyId, {1.0f, 0.0f, 0.0f}) &&
		!world.applySphereForceForStep(fixed, {1.0f, 0.0f, 0.0f}) &&
		!world.applySphereForceForStep(player, {nan, 0.0f, 0.0f}) &&
		!world.applySphereForceForStep(player, {0.0f, infinity, 0.0f}) &&
		world.getSphere(player, observed) && sameBody(observed, before) &&
		world.getSphere(fixed, observed) && sameBody(observed, stationary), "invalid commands preserve bodies");
	CHECK(world.removeSphere(player) && !world.applySphereForceForStep(player, {1.0f, 0.0f, 0.0f}),
		"stale target rejected");
	const BodyId replacement = world.addSphere(initial);
	CHECK(replacement != invalidBodyId && replacement != player &&
		!world.applySphereForceForStep(player, {1.0f, 0.0f, 0.0f}) &&
		world.getSphere(replacement, observed) && sameBody(observed, initial), "stale id does not affect replacement");

	SimulationWorld overflow(1, 0.125f, {0.0f, 0.0f, 0.0f});
	const SphereBody smallMass{{0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, false,
		std::numeric_limits<float>::min()};
	const BodyId tiny = overflow.addSphere(smallMass);
	CHECK(tiny != invalidBodyId && !overflow.applySphereForceForStep(tiny, {1.0f, std::numeric_limits<float>::max(), 1.0f}) &&
		overflow.getSphere(tiny, observed) && sameBody(observed, smallMass), "overflow leaves every component unchanged");

	SimulationWorld failed(2, 2.0f, {0.0f, 0.0f, 0.0f});
	const BodyId commanded = failed.addSphere(initial);
	const BodyId extreme = failed.addSphere({{20.0f, 3.0f, 0.0f}, {std::numeric_limits<float>::max(), 0.0f, 0.0f}, 0.5f});
	CHECK(commanded != invalidBodyId && extreme != invalidBodyId &&
		failed.applySphereForceForStep(commanded, {2.0f, 0.0f, 0.0f}) && failed.getSphere(commanded, observed),
		"force applied before failing step");
	const SphereBody commandedState = observed;
	CHECK(!failed.step() && failed.stepCount() == 0 && failed.getSphere(commanded, observed) &&
		sameBody(observed, commandedState), "failed step preserves already applied force command");
	CHECK(failed.removeSphere(extreme) && failed.step() && failed.getSphere(commanded, observed) &&
		observed.position[0] == 6.0f && observed.velocity[0] == 3.0f, "retry does not require force reapplication");
	std::cout << "Simulation force checks passed.\n";
	return 0;
}
