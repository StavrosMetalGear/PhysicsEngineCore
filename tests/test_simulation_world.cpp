#include "experimental/SimulationWorld.h"

#include <cmath>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>

using namespace physics::experimental;

static_assert(!std::is_copy_constructible_v<SimulationWorld> && !std::is_copy_assignable_v<SimulationWorld>,
	"worlds cannot be copied");
static_assert(!std::is_move_constructible_v<SimulationWorld> && !std::is_move_assignable_v<SimulationWorld>,
	"worlds cannot be moved");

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
	rejected = false;
	try { SimulationWorld invalid(1, 0.1f, {0.0f, 0.0f, 0.0f}, 0); }
	catch (const std::invalid_argument&) { rejected = true; }
	CHECK(rejected, "zero contact iterations rejected");
	rejected = false;
	try { SimulationWorld invalid(1, 0.1f, {0.0f, 0.0f, 0.0f}, 33); }
	catch (const std::invalid_argument&) { rejected = true; }
	CHECK(rejected, "excessive contact iterations rejected");
	SimulationWorld maximumIterations(0, 0.1f, {0.0f, 0.0f, 0.0f}, 32);
	CHECK(maximumIterations.stepCount() == 0 && maximumIterations.step() && maximumIterations.stepCount() == 1,
		"maximum contact iterations accepted and empty step counted");
	const WorldConfiguration maxConfig = maximumIterations.configuration();
	CHECK(maxConfig.capacity == 0 && maxConfig.fixedStepSeconds == 0.1f && maxConfig.contactIterations == 32 &&
		maxConfig.gravity == (std::array<float, 3>{0.0f, 0.0f, 0.0f}), "empty world configuration");

	SimulationWorld world(2, 0.1f, {0.0f, -10.0f, 0.0f});
	WorldConfiguration configCopy = world.configuration();
	CHECK(configCopy.capacity == 2 && configCopy.fixedStepSeconds == 0.1f && configCopy.contactIterations == 1 &&
		configCopy.gravity == (std::array<float, 3>{0.0f, -10.0f, 0.0f}), "default world configuration");
	configCopy.capacity = 99;
	configCopy.fixedStepSeconds = 1.0f;
	configCopy.gravity[1] = 0.0f;
	configCopy.contactIterations = 32;
	CHECK(world.configuration().capacity == 2 && world.configuration().fixedStepSeconds == 0.1f &&
		world.configuration().gravity[1] == -10.0f && world.configuration().contactIterations == 1,
		"configuration is a detached copy");
	const SphereBody initial{{0.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId first = world.addSphere(initial);
	CHECK(first != invalidBodyId && world.bodyCount() == 1 && world.stepCount() == 0, "body added without advancing tick");
	SimulationWorld independent(1, 0.1f, {0.0f, 0.0f, 0.0f});
	const SphereBody independentBody{{9.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId independentId = independent.addSphere(independentBody);
	SphereBody independentState{};
	CHECK(independentId == first && independent.getSphere(first, independentState) &&
		independentState.position == independentBody.position,
		"independent worlds may assign the same numeric id to different bodies");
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
	CHECK(world.stepCount() == 1, "successful step counted");
	CHECK(world.configuration().capacity == 2 && world.configuration().fixedStepSeconds == 0.1f &&
		world.configuration().gravity[1] == -10.0f && world.configuration().contactIterations == 1,
		"configuration remains stable after stepping and adding bodies");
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
	CHECK(world.stepCount() == 12, "lifecycle operations do not advance tick count");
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
	CHECK(controlled.stepCount() == 0, "velocity command does not advance tick count");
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

	SimulationWorld impulses(2, 0.125f, {0.0f, -8.0f, 0.0f});
	const SphereBody impulseBody{{0.0f, 0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId impulseId = impulses.addSphere(impulseBody);
	const BodyId impulseStatic = impulses.addSphere({{10.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	CHECK(impulseId != invalidBodyId && impulseStatic != invalidBodyId &&
		impulses.applySphereImpulse(impulseId, {2.0f, 4.0f, -1.0f}) && impulses.stepCount() == 0 &&
		impulses.getSphere(impulseId, observed) && observed.position == impulseBody.position &&
		near(observed.velocity[0], 3.0f) && near(observed.velocity[1], 4.0f) && near(observed.velocity[2], -1.0f),
		"impulse immediately adds unit-mass velocity without stepping");
	CHECK(!impulses.applySphereImpulse(invalidBodyId, {1.0f, 0.0f, 0.0f}) &&
		!impulses.applySphereImpulse(impulseStatic, {1.0f, 0.0f, 0.0f}) &&
		!impulses.applySphereImpulse(impulseId, {0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f}) &&
		!impulses.applySphereImpulse(impulseId, {0.0f, 0.0f, std::numeric_limits<float>::infinity()}) &&
		impulses.getSphere(impulseId, observed) && near(observed.velocity[0], 3.0f) && near(observed.velocity[1], 4.0f),
		"invalid impulses leave velocity unchanged");
	CHECK(impulses.step() && impulses.getSphere(impulseId, observed) && near(observed.position[0], 0.375f) &&
		near(observed.position[1], 0.875f) && near(observed.velocity[1], 3.0f), "impulse then gravity advances body");
	CHECK(impulses.removeSphere(impulseId) && !impulses.applySphereImpulse(impulseId, {1.0f, 0.0f, 0.0f}),
		"removed impulse target rejected");
	const BodyId impulseReplacement = impulses.addSphere(impulseBody);
	CHECK(impulseReplacement != invalidBodyId && !impulses.applySphereImpulse(impulseId, {1.0f, 0.0f, 0.0f}) &&
		impulses.getSphere(impulseReplacement, observed) && observed.velocity == impulseBody.velocity,
		"stale impulse target cannot affect replacement");
	const float maxImpulse = std::numeric_limits<float>::max();
	CHECK(impulses.setSphereVelocity(impulseReplacement, {0.0f, maxImpulse, 0.0f}) &&
		!impulses.applySphereImpulse(impulseReplacement, {1.0f, maxImpulse, 1.0f}) &&
		impulses.getSphere(impulseReplacement, observed) && observed.velocity[0] == 0.0f &&
		observed.velocity[1] == maxImpulse && observed.velocity[2] == 0.0f,
		"impulse overflow rolls back all velocity components");

	SimulationWorld teleported(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const BodyId movedId = teleported.addSphere(initial);
	const BodyId stillId = teleported.addSphere(secondInitial);
	const std::array<float, 3> destination{4.0f, 3.0f, 1.0f};
	CHECK(teleported.setSpherePosition(movedId, destination) && teleported.getSphere(movedId, observed) &&
		observed.position == destination && observed.velocity == initial.velocity && observed.radius == initial.radius,
		"teleport immediately changes only position");
	CHECK(teleported.stepCount() == 0, "teleport does not advance tick count");
	CHECK(teleported.getSphere(stillId, observedSecond) && observedSecond.position == secondInitial.position &&
		observedSecond.velocity == secondInitial.velocity && observedSecond.radius == secondInitial.radius,
		"teleport preserves other bodies");
	CHECK(!teleported.setSpherePosition(invalidBodyId, destination) && !teleported.setSpherePosition(stillId + 1, destination) &&
		!teleported.setSpherePosition(movedId, {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}) &&
		!teleported.setSpherePosition(movedId, {0.0f, 0.0f, std::numeric_limits<float>::infinity()}),
		"invalid teleport targets and positions rejected");
	CHECK(teleported.getSphere(movedId, observed) && observed.position == destination && observed.velocity == initial.velocity &&
		observed.radius == initial.radius, "failed teleport leaves body unchanged");
	CHECK(teleported.step() && teleported.getSphere(movedId, observed) && near(observed.position[0], 4.1f),
		"teleported body integrates from new position");
	CHECK(teleported.removeSphere(movedId), "remove teleported body");
	const BodyId teleportReplacement = teleported.addSphere(initial);
	CHECK(teleportReplacement != invalidBodyId && !teleported.setSpherePosition(movedId, destination) &&
		teleported.getSphere(teleportReplacement, observed) && observed.position == initial.position,
		"stale teleport target cannot modify replacement");
	CHECK(teleported.setSpherePosition(teleportReplacement, {0.0f, -1.0f, 0.0f}) &&
		teleported.getSphere(teleportReplacement, observed) && near(observed.position[1], -1.0f) &&
		teleported.step() && teleported.getSphere(teleportReplacement, observed) && near(observed.position[1], initial.radius),
		"floor resolves a below-floor teleport on the next step");

	SimulationWorld teleportContact(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const SphereBody resting{{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId teleportA = teleportContact.addSphere(resting);
	SphereBody distant = resting;
	distant.position[0] = 4.0f;
	const BodyId teleportB = teleportContact.addSphere(distant);
	CHECK(teleportContact.setSpherePosition(teleportB, resting.position) && teleportContact.step() &&
		teleportContact.getSphere(teleportA, observed) && teleportContact.getSphere(teleportB, observedSecond) &&
		near(observed.position[0], -0.5f) && near(observedSecond.position[0], 0.5f),
		"overlapping teleport receives discrete contact correction");

	SimulationWorld commandedContact(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const BodyId commandedLeft = commandedContact.addSphere({{-0.6f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId commandedRight = commandedContact.addSphere({{0.6f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(commandedContact.setSphereVelocity(commandedLeft, {1.0f, 0.0f, 0.0f}) &&
		commandedContact.setSphereVelocity(commandedRight, {-1.0f, 0.0f, 0.0f}) && commandedContact.step() &&
		commandedContact.getSphere(commandedLeft, observed) && commandedContact.getSphere(commandedRight, observedSecond) &&
		near(observed.velocity[0], 0.0f) && near(observedSecond.velocity[0], 0.0f),
		"contact response applies to commanded velocities");
	SimulationWorld impulseContact(2, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId impulseMover = impulseContact.addSphere({{-1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId impulseObstacle = impulseContact.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	CHECK(impulseObstacle != invalidBodyId && impulseContact.applySphereImpulse(impulseMover, {1.0f, 0.0f, 0.0f}) &&
		impulseContact.step() && impulseContact.getSphere(impulseMover, observed) &&
		near(observed.position[0], -1.0f) && near(observed.velocity[0], 0.0f),
		"static contact responds to impulse-driven motion");

	SimulationWorld overflow(2, 2.0f, {0.0f, 0.0f, 0.0f});
	const BodyId safe = overflow.addSphere(initial);
	const SphereBody extreme{{0.0f, 2.0f, 0.0f}, {std::numeric_limits<float>::max(), 0.0f, 0.0f}, 0.5f};
	const BodyId extremeId = overflow.addSphere(extreme);
	CHECK(extremeId != invalidBodyId, "finite extreme input accepted");
	CHECK(!overflow.step(), "overflow fails the step");
	CHECK(overflow.stepCount() == 0 && !overflow.step() && overflow.stepCount() == 0,
		"repeated failed steps do not advance tick count");
	CHECK(overflow.getSphere(safe, observed) && observed.position == initial.position && observed.velocity == initial.velocity,
		"failed step leaves earlier bodies unchanged");
	CHECK(overflow.removeSphere(extremeId) && overflow.step() && overflow.stepCount() == 1,
		"successful step after failure advances count once");
	CHECK(overflow.addSphere(extreme) != invalidBodyId && !overflow.step() && overflow.stepCount() == 1,
		"failed step preserves existing successful tick count");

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

	SimulationWorld singlePass(2, 0.125f, {0.0f, 0.0f, 0.0f});
	SimulationWorld explicitPass(2, 0.125f, {0.0f, 0.0f, 0.0f}, 1);
	SimulationWorld multiplePasses(2, 0.125f, {0.0f, 0.0f, 0.0f}, 8);
	const SphereBody restingTop{{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId singleBottom = singlePass.addSphere(bottom);
	const BodyId singleTop = singlePass.addSphere(restingTop);
	CHECK(explicitPass.addSphere(bottom) == singleBottom && explicitPass.addSphere(restingTop) == singleTop &&
		multiplePasses.addSphere(bottom) == singleBottom && multiplePasses.addSphere(restingTop) == singleTop &&
		singlePass.step() && explicitPass.step() && multiplePasses.step(), "contact iteration worlds step");
	CHECK(singlePass.getSphere(singleTop, observed) && explicitPass.getSphere(singleTop, observedSecond) &&
		observed.position == observedSecond.position && observed.velocity == observedSecond.velocity &&
		near(observed.position[1], 1.25f), "default equals explicit single contact pass");
	CHECK(multiplePasses.getSphere(singleTop, observedSecond) && observedSecond.position[1] > observed.position[1] &&
		near(observedSecond.position[1], 1.498046875f) && multiplePasses.getSphere(singleBottom, observed) &&
		near(observed.position[1], 0.5f), "repeated contacts reduce this stack's penetration while respecting floor");

	SimulationWorld touchingFloor(2, 0.125f, {0.0f, 0.0f, 0.0f});
	const SphereBody touchingTop{{0.0f, 1.625f, 0.0f}, {0.0f, -1.0f, 0.0f}, 0.5f};
	const BodyId floorId = touchingFloor.addSphere(bottom);
	const BodyId fallingId = touchingFloor.addSphere(touchingTop);
	CHECK(touchingFloor.step() && touchingFloor.getSphere(floorId, observed) &&
		touchingFloor.getSphere(fallingId, observedSecond) && near(observed.position[1], 0.5f) &&
		near(observed.velocity[1], 0.0f) && near(observedSecond.velocity[1], -0.5f),
		"floor stops downward velocity introduced at exact contact");

	SimulationWorld rising(1, 0.125f, {0.0f, 0.0f, 0.0f});
	const SphereBody belowFloor{{0.0f, 0.25f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.5f};
	const BodyId risingId = rising.addSphere(belowFloor);
	CHECK(rising.step() && rising.getSphere(risingId, observed) && near(observed.position[1], 0.5f) &&
		near(observed.velocity[1], 1.0f), "floor projection preserves upward velocity");

	const SphereBody obstacle{{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
	const SphereBody incoming{{-1.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	for (bool staticFirst : {false, true}) {
		SimulationWorld obstacles(3, 0.125f, {0.0f, 0.0f, 0.0f});
		const BodyId firstObstacle = obstacles.addSphere(staticFirst ? obstacle : incoming);
		const BodyId secondObstacle = obstacles.addSphere(staticFirst ? incoming : obstacle);
		const BodyId staticId = staticFirst ? firstObstacle : secondObstacle;
		const BodyId dynamicId = staticFirst ? secondObstacle : firstObstacle;
		CHECK(staticId != invalidBodyId && dynamicId != invalidBodyId && obstacles.step() &&
			obstacles.getSphere(staticId, observed) && obstacles.getSphere(dynamicId, observedSecond), "static contact step");
		CHECK(observed.position == obstacle.position && observed.velocity == obstacle.velocity && observed.isStatic &&
			near(observedSecond.position[0], -1.0f) && near(observedSecond.velocity[0], 0.0f) && !observedSecond.isStatic,
			"dynamic sphere is corrected against an unmoved static sphere in either order");
		CHECK(!obstacles.setSphereVelocity(staticId, {1.0f, 0.0f, 0.0f}) &&
			obstacles.getSphere(staticId, observed) && observed.velocity == obstacle.velocity,
			"static velocity override rejected");
		CHECK(obstacles.setSpherePosition(staticId, {4.0f, 2.0f, 0.0f}) && obstacles.step() &&
			obstacles.getSphere(staticId, observed) && near(observed.position[0], 4.0f), "static teleport remains fixed");
	}
	SimulationWorld staticWorld(2, 0.125f, {0.0f, -10.0f, 0.0f});
	SphereBody underground = obstacle;
	underground.position[1] = -1.0f;
	SphereBody invalidStatic = obstacle;
	invalidStatic.velocity[0] = 1.0f;
	CHECK(staticWorld.addSphere(invalidStatic) == invalidBodyId, "moving static input rejected");
	const BodyId fixedA = staticWorld.addSphere(underground);
	const BodyId fixedB = staticWorld.addSphere(underground);
	CHECK(fixedA != invalidBodyId && fixedB != invalidBodyId && staticWorld.step() &&
		staticWorld.getSphere(fixedA, observed) && staticWorld.getSphere(fixedB, observedSecond) &&
		observed.position == underground.position && observedSecond.position == underground.position &&
		observed.velocity == underground.velocity && observedSecond.velocity == underground.velocity,
		"overlapping static bodies ignore gravity, floor, and each other");
	BodyId staticMatches[2]{};
	std::size_t staticMatchCount = 0;
	CHECK(staticWorld.querySphere(underground.position, 0.0f, staticMatches, 2, staticMatchCount) &&
		staticMatchCount == 2 && staticMatches[0] == fixedA && staticMatches[1] == fixedB,
		"static spheres are included in queries");
	SimulationWorld departing(2, 0.125f, {0.0f, 0.0f, 0.0f});
	SphereBody away = incoming;
	away.position[0] = -0.75f;
	away.velocity[0] = -1.0f;
	const BodyId awayId = departing.addSphere(away);
	CHECK(departing.addSphere(obstacle) != invalidBodyId && departing.step() && departing.getSphere(awayId, observed) &&
		near(observed.position[0], -1.0f) && near(observed.velocity[0], -1.0f),
		"separating dynamic velocity is preserved against static sphere");

	SimulationWorld contactOverflow(2, 0.1f, {0.0f, 0.0f, 0.0f});
	const float maximum = std::numeric_limits<float>::max();
	const SphereBody huge{{maximum, maximum, 0.0f}, {0.0f, 0.0f, 0.0f}, maximum};
	const BodyId hugeA = contactOverflow.addSphere(huge);
	const BodyId hugeB = contactOverflow.addSphere(huge);
	CHECK(hugeA != invalidBodyId && hugeB != invalidBodyId && !contactOverflow.step(), "contact overflow rejected");
	CHECK(contactOverflow.getSphere(hugeA, observed) && contactOverflow.getSphere(hugeB, observedSecond) &&
		observed.position == huge.position && observedSecond.position == huge.position &&
		observed.velocity == huge.velocity && observedSecond.velocity == huge.velocity, "contact failure rolls back both bodies");
	SimulationWorld staticOverflow(2, 0.1f, {0.0f, 0.0f, 0.0f}, 8);
	SphereBody hugeStatic = huge;
	hugeStatic.isStatic = true;
	const BodyId hugeFixed = staticOverflow.addSphere(hugeStatic);
	const BodyId hugeDynamic = staticOverflow.addSphere(huge);
	CHECK(hugeFixed != invalidBodyId && hugeDynamic != invalidBodyId && !staticOverflow.step() &&
		staticOverflow.stepCount() == 0 &&
		staticOverflow.getSphere(hugeFixed, observed) && staticOverflow.getSphere(hugeDynamic, observedSecond) &&
		observed.position == hugeStatic.position && observed.velocity == hugeStatic.velocity && observed.isStatic &&
		observedSecond.position == huge.position && observedSecond.velocity == huge.velocity && !observedSecond.isStatic,
		"static contact overflow rolls back both bodies");

	SimulationWorld snapshots(3, 0.125f, {0.0f, 0.0f, 0.0f});
	SphereSnapshot copies[3]{};
	std::size_t snapshotCount = 99;
	CHECK(snapshots.copySpheres(nullptr, 0, snapshotCount) && snapshotCount == 0, "empty snapshot count");
	const BodyId snapshotA = snapshots.addSphere(initial);
	const BodyId snapshotB = snapshots.addSphere(secondInitial);
	const BodyId snapshotC = snapshots.addSphere(obstacle);
	CHECK(snapshotA != invalidBodyId && snapshotB != invalidBodyId && snapshotC != invalidBodyId,
		"snapshot bodies added");
	copies[1].id = 99;
	CHECK(snapshots.copySpheres(copies, 1, snapshotCount) && snapshotCount == 3 &&
		copies[0].id == snapshotA && copies[1].id == 99, "truncated snapshot reports total without overwriting");
	CHECK(snapshots.copySpheres(nullptr, 0, snapshotCount) && snapshotCount == 3, "count-only snapshot");
	snapshotCount = 99;
	CHECK(!snapshots.copySpheres(nullptr, 1, snapshotCount) && snapshotCount == 99, "invalid snapshot leaves total unchanged");
	CHECK(snapshots.copySpheres(copies, 3, snapshotCount) && snapshotCount == 3 &&
		copies[0].id == snapshotA && copies[1].id == snapshotB && copies[2].id == snapshotC &&
		copies[0].body.position == initial.position && copies[0].body.velocity == initial.velocity &&
		copies[0].body.radius == initial.radius && !copies[0].body.isStatic && copies[2].body.isStatic,
		"snapshot copies ordered IDs and state");
	for (const SphereSnapshot& copy : copies) {
		if (!copy.body.isStatic) CHECK(snapshots.removeSphere(copy.id), "remove while iterating caller snapshot");
	}
	CHECK(snapshots.bodyCount() == 1 && snapshots.step() && snapshots.getSphere(snapshotC, observed) &&
		observed.position == obstacle.position && copies[0].id == snapshotA && copies[0].body.position == initial.position,
		"snapshot remains unchanged after removals and stepping");
	const BodyId snapshotReplacement = snapshots.addSphere(initial);
	CHECK(snapshotReplacement > snapshotC && snapshots.copySpheres(copies, 3, snapshotCount) && snapshotCount == 2 &&
		copies[0].id == snapshotC && copies[1].id == snapshotReplacement,
		"fresh snapshot reflects removal and replacement order");

	SimulationWorld queries(3, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId queryA = queries.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId queryB = queries.addSphere({{1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId queryC = queries.addSphere({{4.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(queryA != invalidBodyId && queryB != invalidBodyId && queryC != invalidBodyId, "query bodies added");
	BodyId matches[3] = {99, 99, 99};
	std::size_t matchCount = 99;
	CHECK(queries.querySphere({0.0f, 2.0f, 0.0f}, 0.5f, matches, 3, matchCount) &&
		matchCount == 2 && matches[0] == queryA && matches[1] == queryB && matches[2] == 99,
		"query includes touching bodies in insertion order");
	matches[0] = 99;
	CHECK(queries.querySphere({0.0f, 2.0f, 0.0f}, 0.5f, matches, 1, matchCount) &&
		matchCount == 2 && matches[0] == queryA && matches[1] == queryB, "query reports truncation without overwriting buffer");
	CHECK(queries.querySphere({1.5f, 2.0f, 0.0f}, 0.0f, nullptr, 0, matchCount) && matchCount == 1,
		"count-only point query includes sphere boundary");
	CHECK(queries.querySphere({10.0f, 2.0f, 0.0f}, 0.0f, nullptr, 0, matchCount) && matchCount == 0,
		"query with no matches");
	matchCount = 99;
	matches[0] = 99;
	CHECK(!queries.querySphere({0.0f, 2.0f, 0.0f}, -1.0f, matches, 3, matchCount) &&
		!queries.querySphere({std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}, 1.0f, matches, 3, matchCount) &&
		!queries.querySphere({0.0f, 0.0f, 0.0f}, std::numeric_limits<float>::infinity(), matches, 3, matchCount) &&
		!queries.querySphere({0.0f, 0.0f, 0.0f}, 1.0f, nullptr, 1, matchCount) &&
		matchCount == 99 && matches[0] == 99, "invalid queries leave outputs unchanged");
	CHECK(queries.removeSphere(queryA) && queries.setSpherePosition(queryC, {0.0f, 2.0f, 0.0f}) &&
		queries.querySphere({0.0f, 2.0f, 0.0f}, 0.5f, matches, 3, matchCount) &&
		matchCount == 2 && matches[0] == queryB && matches[1] == queryC,
		"query reflects removals and immediate teleports");
	CHECK(queries.setSphereVelocity(queryC, {16.0f, 0.0f, 0.0f}) && queries.step() &&
		queries.querySphere({2.0f, 2.0f, 0.0f}, 0.0f, matches, 3, matchCount) &&
		matchCount == 1 && matches[0] == queryC, "query reflects stepped positions");
	SimulationWorld extremeQuery(1, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId extremeQueryId = extremeQuery.addSphere({{maximum, maximum, 0.0f}, {0.0f, 0.0f, 0.0f}, maximum});
	CHECK(extremeQueryId != invalidBodyId && extremeQuery.querySphere({-maximum, maximum, 0.0f}, maximum,
		matches, 3, matchCount) && matchCount == 1 && matches[0] == extremeQueryId,
		"query handles finite extreme touching values");
	CHECK(extremeQuery.querySphere({-maximum, -maximum, 0.0f}, maximum, matches, 3, matchCount) &&
		matchCount == 0, "query rejects extreme separated spheres");
	const float tiny = std::numeric_limits<float>::min();
	SimulationWorld tinyQuery(1, 0.125f, {0.0f, 0.0f, 0.0f});
	CHECK(tinyQuery.addSphere({{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, tiny, true}) != invalidBodyId &&
		tinyQuery.querySphere({4.0f * tiny, 0.0f, 0.0f}, tiny, matches, 3, matchCount) && matchCount == 0 &&
		tinyQuery.queryAabb({4.0f * tiny, 0.0f, 0.0f}, {4.0f * tiny, 0.0f, 0.0f}, matches, 3, matchCount) &&
		matchCount == 0, "tiny separated overlap queries do not underflow");

	SimulationWorld regions(4, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId regionA = regions.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId regionB = regions.addSphere({{1.5f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f, true});
	const BodyId regionC = regions.addSphere({{1.4f, 3.4f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(regionA != invalidBodyId && regionB != invalidBodyId && regionC != invalidBodyId, "region bodies added");
	BodyId regionMatches[4] = {99, 99, 99, 99};
	std::size_t regionCount = 99;
	CHECK(regions.queryAabb({-1.0f, 1.0f, -1.0f}, {1.0f, 3.0f, 1.0f}, regionMatches, 4, regionCount) &&
		regionCount == 2 && regionMatches[0] == regionA && regionMatches[1] == regionB && regionMatches[2] == 99,
		"region includes interior and face contact but rejects bounding-box corner false positive");
	regionMatches[1] = 77;
	CHECK(regions.queryAabb({-1.0f, 1.0f, -1.0f}, {1.0f, 3.0f, 1.0f}, regionMatches, 1, regionCount) &&
		regionCount == 2 && regionMatches[0] == regionA && regionMatches[1] == 77, "region reports truncated results");
	CHECK(regions.queryAabb({1.0f, 2.0f, 0.0f}, {1.0f, 2.0f, 0.0f}, nullptr, 0, regionCount) && regionCount == 1,
		"degenerate point box includes touching sphere");
	CHECK(regions.queryAabb({10.0f, 10.0f, 10.0f}, {11.0f, 11.0f, 11.0f}, nullptr, 0, regionCount) &&
		regionCount == 0, "empty region");
	regionCount = 99;
	regionMatches[0] = 77;
	CHECK(!regions.queryAabb({1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 1.0f}, regionMatches, 4, regionCount) &&
		!regions.queryAabb({0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f}, {1.0f, 1.0f, 1.0f}, regionMatches, 4, regionCount) &&
		!regions.queryAabb({0.0f, 0.0f, 0.0f}, {1.0f, std::numeric_limits<float>::infinity(), 1.0f}, regionMatches, 4, regionCount) &&
		!regions.queryAabb({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, nullptr, 1, regionCount) &&
		regionCount == 99 && regionMatches[0] == 77, "invalid region queries leave outputs unchanged");
	CHECK(regions.removeSphere(regionA) && regions.setSpherePosition(regionC, {0.0f, 2.0f, 0.0f}) &&
		regions.queryAabb({-1.0f, 1.0f, -1.0f}, {1.0f, 3.0f, 1.0f}, regionMatches, 4, regionCount) &&
		regionCount == 2 && regionMatches[0] == regionB && regionMatches[1] == regionC,
		"region reflects removal and teleport in insertion order");
	CHECK(regions.setSphereVelocity(regionC, {-16.0f, 0.0f, 0.0f}) && regions.step() &&
		regions.queryAabb({-2.0f, 2.0f, 0.0f}, {-2.0f, 2.0f, 0.0f}, regionMatches, 4, regionCount) &&
		regionCount == 1 && regionMatches[0] == regionC, "region reflects stepped position");
	CHECK(extremeQuery.queryAabb({-maximum, maximum, 0.0f}, {-maximum, maximum, 0.0f},
		regionMatches, 4, regionCount) && regionCount == 0, "extreme separated region does not overflow");
	CHECK(extremeQuery.queryAabb({0.0f, maximum, 0.0f}, {0.0f, maximum, 0.0f},
		regionMatches, 4, regionCount) && regionCount == 1 && regionMatches[0] == extremeQueryId,
		"extreme region touching sphere detected");

	SimulationWorld replayA(3, 0.125f, {0.0f, -2.0f, 0.0f});
	SimulationWorld replayB(3, 0.125f, {0.0f, -2.0f, 0.0f});
	const SphereBody replayFirst{{-1.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f};
	const SphereBody replaySecond{{1.0f, 2.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, 0.5f};
	const BodyId replayFirstId = replayA.addSphere(replayFirst);
	const BodyId replaySecondId = replayA.addSphere(replaySecond);
	CHECK(replayFirstId != invalidBodyId && replaySecondId != invalidBodyId &&
		replayB.addSphere(replayFirst) == replayFirstId && replayB.addSphere(replaySecond) == replaySecondId,
		"replay creates matching identifiers");
	BodyId replayReplacement = invalidBodyId;
	for (int tick = 0; tick < 16; ++tick) {
		if (tick == 3) {
			CHECK(replayA.setSphereVelocity(replayFirstId, {2.0f, 0.0f, 0.0f}) &&
				replayB.setSphereVelocity(replayFirstId, {2.0f, 0.0f, 0.0f}), "replay velocity command");
		}
		if (tick == 6) {
			CHECK(replayA.setSpherePosition(replaySecondId, {0.0f, 1.0f, 0.0f}) &&
				replayB.setSpherePosition(replaySecondId, {0.0f, 1.0f, 0.0f}), "replay teleport command");
		}
		if (tick == 9) {
			CHECK(replayA.removeSphere(replaySecondId) && replayB.removeSphere(replaySecondId), "replay removal");
			replayReplacement = replayA.addSphere(replaySecond);
			CHECK(replayReplacement != invalidBodyId && replayB.addSphere(replaySecond) == replayReplacement &&
				!replayA.setSphereVelocity(replaySecondId, {0.0f, 0.0f, 0.0f}) &&
				!replayB.setSphereVelocity(replaySecondId, {0.0f, 0.0f, 0.0f}), "replay replacement and stale ID");
		}
		CHECK(replayA.step() && replayB.step() && replayA.bodyCount() == replayB.bodyCount() &&
			replayA.stepCount() == static_cast<std::uint64_t>(tick + 1) && replayB.stepCount() == replayA.stepCount(),
			"replay step and tick counts");
		const BodyId activeSecond = tick < 9 ? replaySecondId : replayReplacement;
		for (const BodyId id : {replayFirstId, activeSecond}) {
			CHECK(replayA.getSphere(id, observed) && replayB.getSphere(id, observedSecond) &&
				observed.position == observedSecond.position && observed.velocity == observedSecond.velocity &&
				observed.radius == observedSecond.radius && observed.isStatic == observedSecond.isStatic,
				"matching replay state after each tick");
		}
	}
	std::cout << "Simulation world checks passed.\n";
	return 0;
}
