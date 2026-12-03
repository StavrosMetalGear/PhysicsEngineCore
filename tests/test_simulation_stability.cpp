#include "experimental/SimulationWorld.h"

#include <cmath>
#include <iostream>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

// Evidence for the stability guidance in experimental/PHASE17_DESIGN.md: discrete contacts
// stay reliable while per-step displacement |v|*dt does not exceed the smallest radius of
// the bodies that may collide, and tunneling is expected well beyond it. The limit is
// guidance only; the world does not enforce it.

namespace {

constexpr float radius = 0.5f;
constexpr float tolerance = 1.0e-4f;
constexpr int startPhases = 16;
constexpr int steps = 12;

float boundSpeed(float dt)
{
	return radius / dt;
}

// A dynamic sphere approaches a static sphere at x=0 along +X at exactly the guidance bound.
// Each start phase places the first contact at a different point inside a step.
bool sphereAtBound(float dt)
{
	const float speed = boundSpeed(dt);
	const float contact = 2.0f * radius;
	for (int phase = 0; phase < startPhases; ++phase) {
		SimulationWorld world(2, dt, {0.0f, 0.0f, 0.0f});
		const float gap = radius * static_cast<float>(phase + 1) / startPhases;
		const BodyId moving = world.addSphere({{-(contact + gap), 2.0f, 0.0f}, {speed, 0.0f, 0.0f}, radius});
		const BodyId fixed = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, radius, true});
		if (moving == invalidBodyId || fixed == invalidBodyId) return false;
		for (int index = 0; index < steps; ++index) {
			if (!world.step()) return false;
			SphereBody body{};
			if (!world.getSphere(moving, body)) return false;
			// Never on or past the far side of the static sphere.
			if (!(body.position[0] <= -contact + tolerance)) return false;
		}
		SphereBody body{};
		if (!world.getSphere(moving, body)) return false;
		if (std::fabs(body.position[0] + contact) > tolerance || body.velocity[0] != 0.0f) return false;
		if (world.stepCount() != static_cast<std::uint64_t>(steps)) return false;
	}
	return true;
}

// A dynamic sphere falls onto the floor at exactly the guidance bound (no gravity, so the
// speed stays at the bound until contact).
bool floorAtBound(float dt)
{
	const float speed = boundSpeed(dt);
	for (int phase = 0; phase < startPhases; ++phase) {
		SimulationWorld world(1, dt, {0.0f, 0.0f, 0.0f});
		const float gap = radius * static_cast<float>(phase + 1) / startPhases;
		const BodyId moving = world.addSphere({{0.0f, radius + gap, 0.0f}, {0.0f, -speed, 0.0f}, radius});
		if (moving == invalidBodyId) return false;
		for (int index = 0; index < steps; ++index) {
			if (!world.step()) return false;
			SphereBody body{};
			if (!world.getSphere(moving, body) || body.position[1] < radius) return false;
		}
		SphereBody body{};
		if (!world.getSphere(moving, body)) return false;
		if (body.position[1] != radius || body.velocity[1] != 0.0f) return false;
	}
	return true;
}

// A dynamic sphere approaches the -X face of a thin static box at exactly the guidance bound.
bool boxAtBound(float dt)
{
	const float speed = boundSpeed(dt);
	const float thickness = 0.05f;
	for (int phase = 0; phase < startPhases; ++phase) {
		SimulationWorld world(2, dt, {0.0f, 0.0f, 0.0f});
		const float gap = radius * static_cast<float>(phase + 1) / startPhases;
		const BodyId moving = world.addSphere({{-(radius + gap), 2.0f, 0.0f}, {speed, 0.0f, 0.0f}, radius});
		const BodyId wall = world.addStaticBox({{0.0f, 0.0f, -2.0f}, {thickness, 4.0f, 2.0f}});
		if (moving == invalidBodyId || wall == invalidBodyId) return false;
		for (int index = 0; index < steps; ++index) {
			if (!world.step()) return false;
			SphereBody body{};
			if (!world.getSphere(moving, body) || !(body.position[0] <= -radius + tolerance)) return false;
		}
		SphereBody body{};
		if (!world.getSphere(moving, body)) return false;
		if (std::fabs(body.position[0] + radius) > tolerance || body.velocity[0] != 0.0f) return false;
	}
	return true;
}

}

int main()
{
	for (float dt : {1.0f / 60.0f, 0.125f}) {
		CHECK(sphereAtBound(dt), "sphere at the guidance bound stops at a static sphere, dt=" << dt);
		CHECK(floorAtBound(dt), "sphere at the guidance bound rests on the floor, dt=" << dt);
		CHECK(boxAtBound(dt), "sphere at the guidance bound stops at a thin static box, dt=" << dt);
	}

	// Documented limit: displacement greater than twice the combined radii per step jumps
	// over a static sphere without any contact being detected.
	for (float dt : {1.0f / 60.0f, 0.125f}) {
		const float contact = 2.0f * radius;
		const float displacement = 2.5f * contact;
		const float speed = displacement / dt;
		SimulationWorld world(2, dt, {0.0f, 0.0f, 0.0f});
		const BodyId moving = world.addSphere({{-(contact + 0.25f), 2.0f, 0.0f}, {speed, 0.0f, 0.0f}, radius});
		const BodyId fixed = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, radius, true});
		CHECK(moving != invalidBodyId && fixed != invalidBodyId, "tunneling scene created");
		CHECK(world.step(), "tunneling step succeeds");
		SphereBody body{};
		CHECK(world.getSphere(moving, body), "tunneling body accessible");
		CHECK(body.position[0] > contact, "fast sphere passes through the static sphere (expected tunneling), dt=" << dt);
		CHECK(body.velocity[0] == speed, "no contact response was applied while tunneling, dt=" << dt);
		CHECK(world.step() && world.getSphere(moving, body) && body.position[0] > contact && body.velocity[0] == speed,
			"sphere continues beyond the obstacle, dt=" << dt);
	}

	std::cout << "simulation stability guidance tests passed\n";
	return 0;
}
