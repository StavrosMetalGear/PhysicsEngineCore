#include "examples/simulation_chunk_step_guard.h"

#include <cfenv>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

using namespace simulation_chunk_step_guard;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static Chunk makeChunk()
{
	return {{SphereBody{{50.0f, 4.0f, 0.0f}, {}, 0.5f, true},
		SphereBody{{-50.0f, 4.0f, 0.0f}, {}, 0.5f, true}}};
}

static bool same(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius &&
		a.isStatic == b.isStatic && a.mass == b.mass;
}

int main()
{
	std::uint32_t seed = 0x12345678u;
	std::size_t stepped = 0, paused = 0;
	for (int i = 0; i < 1000; ++i) {
		seed = seed * 1664525u + 1013904223u;
		const float x = static_cast<float>(static_cast<int>(seed % 1801u) - 900) / 100.0f;
		seed = seed * 1664525u + 1013904223u;
		const float velocity = static_cast<float>(static_cast<int>(seed % 801u) - 400) / 100.0f;
		const SphereBody initial{{x, 3.0f, 0.0f}, {velocity, 0.0f, 0.0f}, 0.5f};
		SimulationWorld guarded(3, 0.125f, {0.0f, 0.0f, 0.0f}, 4);
		SimulationWorld reference(3, 0.125f, {0.0f, 0.0f, 0.0f}, 4);
		Chunk a = makeChunk(), b = makeChunk();
		const BodyId player = guarded.addSphere(initial);
		const BodyId referencePlayer = reference.addSphere(initial);
		CHECK(player && referencePlayer && load(guarded, a) && load(reference, b), "worlds created");
		const Result result = guardedStep(guarded, a, player, -8.0f, 8.0f, 0.4f);
		SphereBody observed{}, expected{};
		CHECK(guarded.getSphere(player, observed), "player present");
		if (result == Result::Paused) {
			++paused;
			CHECK(guarded.stepCount() == 0 && same(observed, initial), "paused step preserves body and tick");
		} else {
			++stepped;
			CHECK(result == Result::Stepped && reference.step() && reference.getSphere(referencePlayer, expected) &&
				same(observed, expected) && guarded.stepCount() == 1, "accepted step matches exhaustive world");
			CHECK(static_cast<double>(observed.position[0]) - observed.radius > -8.0 &&
				static_cast<double>(observed.position[0]) + observed.radius < 8.0 &&
				std::fabs(static_cast<double>(observed.position[0]) - x) <= 0.4,
				"accepted body stays strictly inside declared bounds and displacement limit");
		}
	}
	CHECK(stepped > 0 && paused > 0, "exercise accepted and rejected samples");

	SimulationWorld world(3, 0.5f, {0.0f, 0.0f, 0.0f});
	Chunk chunk = makeChunk();
	const BodyId player = world.addSphere({{0.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(player && load(world, chunk), "boundary world setup");
	CHECK(guardedStep(world, chunk, player, -2.0f, 1.0f, 1.0f) == Result::Paused && world.stepCount() == 0,
		"exact boundary contact pauses");
	CHECK(guardedStep(world, chunk, player, -2.0f, std::nextafter(1.0f, 2.0f), 1.0f) == Result::Stepped,
		"one float step of clearance accepts");
	CHECK(world.setSpherePosition(player, {0.0f, 3.0f, 0.0f}) &&
		guardedStep(world, chunk, player, -2.0f, 2.0f, 0.5f) == Result::Paused,
		"displacement limit requires rounding margin");
	const int previousRounding = std::fegetround();
	if (previousRounding != -1 && std::fesetround(FE_DOWNWARD) == 0) {
		const Result result = guardedStep(world, chunk, player, -2.0f, 2.0f, 1.0f);
		const int restored = std::fesetround(previousRounding);
		CHECK(restored == 0 && result == Result::Paused && world.stepCount() == 1,
			"non-nearest rounding is rejected and restored");
	}
	const auto oldId = chunk.ids[0];
	CHECK(world.removeSphere(oldId) && guardedStep(world, chunk, player, -2.0f, 2.0f, 1.0f) == Result::Paused,
		"removed chunk body pauses");
	SimulationWorld other(3, 0.5f, {0.0f, 0.0f, 0.0f});
	CHECK(guardedStep(other, chunk, player, -2.0f, 2.0f, 1.0f) == Result::Paused && other.stepCount() == 0,
		"wrong world pauses");
	const float maximum = std::numeric_limits<float>::max();
	SimulationWorld extreme(3, 2.0f, {0.0f, 0.0f, 0.0f});
	Chunk extremeChunk = makeChunk();
	const BodyId extremePlayer = extreme.addSphere({{0.0f, 3.0f, 0.0f}, {maximum, 0.0f, 0.0f}, 0.5f});
	CHECK(extremePlayer && load(extreme, extremeChunk) &&
		guardedStep(extreme, extremeChunk, extremePlayer, -maximum, maximum, maximum) == Result::Paused &&
		extreme.stepCount() == 0, "overflowing predicted movement pauses without stepping");
	SimulationWorld changed(3, 0.5f, {0.0f, 0.0f, 0.0f});
	Chunk changedChunk = makeChunk();
	const BodyId changedPlayer = changed.addSphere({{0.0f, 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
	CHECK(changedPlayer && load(changed, changedChunk) &&
		guardedStep(changed, changedChunk, changedPlayer, -2.0f, 2.0f, 1.0f) == Result::Stepped &&
		changed.setSpherePosition(changedChunk.ids[0], {1.0f, 3.0f, 0.0f}) &&
		guardedStep(changed, changedChunk, changedPlayer, -2.0f, 2.0f, 1.0f) == Result::Paused &&
		changed.stepCount() == 1, "next step rechecks geometry after host mutation");
	std::cout << "Guard differential checks passed: " << stepped << " stepped, " << paused << " paused.\n";
	return 0;
}
