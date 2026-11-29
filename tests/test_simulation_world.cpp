#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool near(float actual, float expected)
{
	return std::fabs(actual - expected) < 1.0e-5f;
}

int main()
{
	bool rejected = false;
	try { SimulationWorld invalid(1, 0.0f, {0.0f, -10.0f, 0.0f}); }
	catch (const std::invalid_argument&) { rejected = true; }
	CHECK(rejected, "zero timestep rejected");
	rejected = false;
	try { SimulationWorld invalid(1, 0.1f, {0.0f, std::numeric_limits<float>::infinity(), 0.0f}); }
	catch (const std::invalid_argument&) { rejected = true; }
	CHECK(rejected, "non-finite gravity rejected");

	SimulationWorld world(2, 0.1f, {0.0f, -10.0f, 0.0f});
	const SphereBody initial{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId first = world.addSphere(initial);
	CHECK(first != invalidBodyId && world.bodyCount() == 1, "body added");
	SphereBody invalid = initial;
	invalid.radius = 0.0f;
	CHECK(world.addSphere(invalid) == invalidBodyId && world.bodyCount() == 1, "invalid radius rejected");
	invalid = initial;
	invalid.position[0] = std::numeric_limits<float>::quiet_NaN();
	CHECK(world.addSphere(invalid) == invalidBodyId, "non-finite position rejected");
	SphereBody secondInitial = initial;
	secondInitial.position[2] = 2.0f;
	const BodyId second = world.addSphere(secondInitial);
	CHECK(second != invalidBodyId && second != first, "distinct identifiers");
	CHECK(world.addSphere(initial) == invalidBodyId && world.bodyCount() == 2, "capacity enforced");
	SphereBody observed{};
	CHECK(!world.getSphere(invalidBodyId, observed), "unknown identifier rejected");
	CHECK(world.step() && world.getSphere(first, observed), "first step");
	CHECK(near(observed.position[0], 0.1f) && near(observed.position[1], 1.9f) &&
		near(observed.velocity[1], -1.0f), "semi-implicit Euler gravity");
	for (int i = 0; i < 9; ++i) CHECK(world.step(), "falling step");
	CHECK(world.getSphere(first, observed), "first body accessible");
	CHECK(near(observed.position[1], 0.5f) && near(observed.velocity[1], 0.0f), "floor contact");
	SphereBody observedSecond{};
	CHECK(world.getSphere(second, observedSecond), "second body accessible");
	CHECK(near(observed.position[0], observedSecond.position[0]) &&
		near(observed.position[1], observedSecond.position[1]) && observed.velocity == observedSecond.velocity,
		"separated bodies follow the same trajectory");

	CHECK(!world.removeSphere(invalidBodyId) && world.bodyCount() == 2, "invalid removal unchanged");
	CHECK(world.removeSphere(first) && world.bodyCount() == 1, "remove first body");
	const SphereBody sentinel{{42.0f, 43.0f, 44.0f}, {1.0f, 2.0f, 3.0f}, 2.0f};
	observed = sentinel;
	CHECK(!world.getSphere(first, observed) && observed.position == sentinel.position &&
		observed.velocity == sentinel.velocity && observed.radius == sentinel.radius, "removed ID leaves output unchanged");
	CHECK(!world.removeSphere(first) && world.bodyCount() == 1, "repeated removal unchanged");
	const BodyId replacement = world.addSphere(initial);
	CHECK(replacement > second && world.bodyCount() == 2, "capacity reused with a new identifier");
	CHECK(world.getSphere(second, observed) && observed.position == observedSecond.position &&
		observed.velocity == observedSecond.velocity, "surviving identifier and state preserved");
	CHECK(world.step(), "step after removal and replacement");
	CHECK(world.getSphere(second, observed) && near(observed.position[1], 0.5f), "survivor remains on floor");
	CHECK(world.getSphere(replacement, observed) && near(observed.position[1], 1.9f), "replacement advances");
	CHECK(world.removeSphere(replacement) && world.bodyCount() == 1, "remove last body");
	CHECK(world.removeSphere(second) && world.bodyCount() == 0 && world.step(), "remove final body and step empty world");
	const BodyId afterEmpty = world.addSphere(initial);
	CHECK(afterEmpty > replacement && !world.getSphere(first, observed) && !world.getSphere(second, observed),
		"identifiers remain stale after the world is emptied");

	SimulationWorld middle(3, 0.1f, {0.0f, 0.0f, 0.0f});
	const BodyId a = middle.addSphere(initial);
	const BodyId b = middle.addSphere(secondInitial);
	SphereBody thirdInitial = initial;
	thirdInitial.position[2] = 4.0f;
	const BodyId c = middle.addSphere(thirdInitial);
	CHECK(middle.removeSphere(b) && middle.bodyCount() == 2, "remove middle body");
	CHECK(middle.getSphere(a, observed) && middle.getSphere(c, observedSecond), "middle removal preserves both neighbors");
	CHECK(middle.step() && middle.getSphere(c, observedSecond) && near(observedSecond.position[0], 0.1f),
		"body after removed middle entry still advances");

	SimulationWorld controlled(2, 0.1f, {0.0f, -10.0f, 0.0f});
	const BodyId controlledId = controlled.addSphere(initial);
	const BodyId neighborId = controlled.addSphere(secondInitial);
	const std::array<float, 3> commandedVelocity{2.0f, 0.0f, 0.0f};
	CHECK(controlled.setSphereVelocity(controlledId, commandedVelocity), "set live body velocity");
	CHECK(controlled.getSphere(controlledId, observed) && observed.position == initial.position &&
		observed.radius == initial.radius && observed.velocity == commandedVelocity, "velocity override preserves position and radius");
	CHECK(controlled.getSphere(neighborId, observedSecond) && observedSecond.position == secondInitial.position &&
		observedSecond.velocity == secondInitial.velocity && observedSecond.radius == secondInitial.radius,
		"velocity override preserves other bodies");
	CHECK(!controlled.setSphereVelocity(invalidBodyId, commandedVelocity) &&
		!controlled.setSphereVelocity(neighborId + 1, commandedVelocity), "unknown velocity target rejected");
	CHECK(!controlled.setSphereVelocity(controlledId, {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}) &&
		!controlled.setSphereVelocity(controlledId, {0.0f, std::numeric_limits<float>::infinity(), 0.0f}),
		"non-finite velocity rejected");
	CHECK(controlled.getSphere(controlledId, observed) && observed.velocity == commandedVelocity &&
		observed.position == initial.position, "failed velocity overrides leave state unchanged");
	CHECK(controlled.step() && controlled.getSphere(controlledId, observed) && near(observed.position[0], 0.2f) &&
		near(observed.position[1], 1.9f) && near(observed.velocity[1], -1.0f),
		"commanded velocity and gravity applied on next step");
	CHECK(controlled.removeSphere(controlledId) && !controlled.setSphereVelocity(controlledId, commandedVelocity),
		"removed velocity target rejected");
	const BodyId controlledReplacement = controlled.addSphere(initial);
	CHECK(controlledReplacement != invalidBodyId && !controlled.setSphereVelocity(controlledId, commandedVelocity) &&
		controlled.getSphere(controlledReplacement, observed) && observed.velocity == initial.velocity,
		"stale velocity target cannot modify replacement");

	SimulationWorld commandedContact(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const BodyId commandedLeft = commandedContact.addSphere({{-0.6f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId commandedRight = commandedContact.addSphere({{0.6f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(commandedContact.setSphereVelocity(commandedLeft, {1.0f, 0.0f, 0.0f}) &&
		commandedContact.setSphereVelocity(commandedRight, {-1.0f, 0.0f, 0.0f}) && commandedContact.step() &&
		commandedContact.getSphere(commandedLeft, observed) && commandedContact.getSphere(commandedRight, observedSecond) &&
		near(observed.velocity[0], 0.0f) && near(observedSecond.velocity[0], 0.0f),
		"contact response applies to commanded velocities");

	SimulationWorld overflow(2, 2.0f, {0.0f, 0.0f, 0.0f});
	const BodyId safe = overflow.addSphere(initial);
	const SphereBody extreme{{0.0f, 2.0f, 0.0f}, {std::numeric_limits<float>::max(), 0.0f, 0.0f}, 0.5f};
	CHECK(overflow.addSphere(extreme) != invalidBodyId, "finite extreme input accepted");
	CHECK(!overflow.step(), "overflow fails the step");
	CHECK(overflow.getSphere(safe, observed) && observed.position == initial.position && observed.velocity == initial.velocity,
		"failed step leaves earlier bodies unchanged");

	SimulationWorld contact(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const SphereBody left{{-0.6f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody right{{0.6f, 2.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId leftId = contact.addSphere(left);
	const BodyId rightId = contact.addSphere(right);
	CHECK(contact.step() && contact.getSphere(leftId, observed) && contact.getSphere(rightId, observedSecond),
		"head-on contact step");
	CHECK(near(observed.position[0], -0.5f) && near(observedSecond.position[0], 0.5f) &&
		near(observed.velocity[0], 0.0f) && near(observedSecond.velocity[0], 0.0f),
		"equal mass contact removes approaching normal velocity");

	SimulationWorld overlapping(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const SphereBody movingApart{{0.0f, 2.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody otherApart{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId apartA = overlapping.addSphere(movingApart);
	const BodyId apartB = overlapping.addSphere(otherApart);
	CHECK(overlapping.step() && overlapping.getSphere(apartA, observed) && overlapping.getSphere(apartB, observedSecond),
		"overlapping separating bodies step");
	CHECK(near(observed.position[0], -0.5f) && near(observedSecond.position[0], 0.5f) &&
		near(observed.velocity[0], -1.0f) && near(observedSecond.velocity[0], 1.0f),
		"overlap correction preserves separating velocities");

	SimulationWorld coincident(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const SphereBody stationary{{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId coincidentA = coincident.addSphere(stationary);
	const BodyId coincidentB = coincident.addSphere(stationary);
	CHECK(coincident.step() && coincident.getSphere(coincidentA, observed) && coincident.getSphere(coincidentB, observedSecond) &&
		near(observed.position[0], -0.5f) && near(observedSecond.position[0], 0.5f),
		"coincident centers use deterministic fallback normal");

	SimulationWorld stacked(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const SphereBody bottom{{0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody top{{0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 0.5f};
	const BodyId bottomId = stacked.addSphere(bottom);
	CHECK(stacked.addSphere(top) != invalidBodyId && stacked.step() && stacked.getSphere(bottomId, observed) &&
		near(observed.position[1], 0.5f) && near(observed.velocity[1], 0.0f), "floor reapplied after contact");

	SimulationWorld contactOverflow(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const float maximum = std::numeric_limits<float>::max();
	const SphereBody huge{{maximum, maximum, 0.0f}, {0.0f, 0.0f, 0.0f}, maximum};
	const BodyId hugeA = contactOverflow.addSphere(huge);
	const BodyId hugeB = contactOverflow.addSphere(huge);
	CHECK(hugeA != invalidBodyId && hugeB != invalidBodyId && !contactOverflow.step(), "contact overflow rejected");
	CHECK(contactOverflow.getSphere(hugeA, observed) && contactOverflow.getSphere(hugeB, observedSecond) &&
		observed.position == huge.position && observedSecond.position == huge.position &&
		observed.velocity == huge.velocity && observedSecond.velocity == huge.velocity, "contact failure rolls back both bodies");
	std::cout << "Simulation world checks passed.\n";
	return 0;
}
