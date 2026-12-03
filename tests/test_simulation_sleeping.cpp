#include "examples/simulation_replay.h"
#include "experimental/SimulationWorld.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

// Integration tests for opt-in sleeping (roadmap item 160). Semantics are documented in
// experimental/README.md and experimental/PHASE17_DESIGN.md.

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr std::array<float, 3> gravity{0.0f, -9.81f, 0.0f};
constexpr float radius = 0.5f;
constexpr unsigned int requiredSteps = 10;
const SleepConfiguration sleepOn{true, 0.05f, requiredSteps};

bool asleep(const SimulationWorld& world, BodyId id)
{
	bool sleeping = false;
	return world.isSphereSleeping(id, sleeping) && sleeping;
}

bool awake(const SimulationWorld& world, BodyId id)
{
	bool sleeping = true;
	return world.isSphereSleeping(id, sleeping) && !sleeping;
}

bool stepTimes(SimulationWorld& world, unsigned int count)
{
	for (unsigned int index = 0; index < count; ++index) if (!world.step()) return false;
	return true;
}

SphereBody resting(float x)
{
	return {{x, radius, 0.0f}, {0.0f, 0.0f, 0.0f}, radius};
}

bool sameBytes(const SphereSnapshot& a, const SphereSnapshot& b)
{
	return a.id == b.id && std::memcmp(&a.body.position, &b.body.position, sizeof(a.body.position)) == 0 &&
		std::memcmp(&a.body.velocity, &b.body.velocity, sizeof(a.body.velocity)) == 0 &&
		std::memcmp(&a.body.radius, &b.body.radius, sizeof(float)) == 0 &&
		std::memcmp(&a.body.mass, &b.body.mass, sizeof(float)) == 0 && a.body.isStatic == b.body.isStatic;
}

// A world with one sleeping sphere resting on the floor at x.
bool sleepingOnFloor(SimulationWorld& world, float x, BodyId& id)
{
	id = world.addSphere(resting(x));
	return id != invalidBodyId && stepTimes(world, requiredSteps) && asleep(world, id);
}

}

int main()
{
	// Configuration: disabled by default, validated, returned by configuration().
	{
		SimulationWorld defaults(1, dt, gravity);
		const WorldConfiguration config = defaults.configuration();
		CHECK(!config.sleep.enabled && config.sleep.linearSpeedThreshold == 0.0f && config.sleep.requiredSteps == 1,
			"sleeping is disabled by default");
		SimulationWorld configured(1, dt, gravity, 2, 0.0f, 0.0f, sleepOn);
		const WorldConfiguration stored = configured.configuration();
		CHECK(stored.sleep.enabled && stored.sleep.linearSpeedThreshold == 0.05f && stored.sleep.requiredSteps == requiredSteps,
			"sleep configuration is returned");
		const SleepConfiguration invalid[] = {
			{true, -0.01f, 1}, {true, std::numeric_limits<float>::quiet_NaN(), 1},
			{true, std::numeric_limits<float>::infinity(), 1}, {true, 0.1f, 0}, {false, -1.0f, 1}, {false, 0.0f, 0}};
		for (const SleepConfiguration& sleep : invalid) {
			bool threw = false;
			try { SimulationWorld rejected(1, dt, gravity, 1, 0.0f, 0.0f, sleep); }
			catch (const std::invalid_argument&) { threw = true; }
			CHECK(threw, "invalid sleep configuration is rejected");
		}
		SimulationWorld zeroThreshold(1, dt, gravity, 1, 0.0f, 0.0f, {true, 0.0f, 1});
		CHECK(zeroThreshold.configuration().sleep.linearSpeedThreshold == 0.0f, "zero threshold is valid");
	}

	// Disabled: a resting sphere never sleeps.
	{
		SimulationWorld world(1, dt, gravity);
		const BodyId id = world.addSphere(resting(0.0f));
		CHECK(stepTimes(world, 100) && awake(world, id), "disabled world never sleeps");
		bool sleeping = true;
		CHECK(!world.isSphereSleeping(id + 1, sleeping) && sleeping, "unknown ID query fails without writing");
	}

	// Falls asleep resting on the floor after exactly requiredSteps quiet steps.
	{
		SimulationWorld world(2, dt, gravity, 1, 0.0f, 0.0f, sleepOn);
		const BodyId id = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, radius});
		const BodyId fixed = world.addSphere({{5.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, radius, true});
		unsigned int stepsTaken = 0;
		while (awake(world, id) && stepsTaken < 600) { CHECK(world.step(), "step succeeds"); ++stepsTaken; }
		CHECK(asleep(world, id) && stepsTaken > requiredSteps, "dropped sphere falls asleep on the floor");
		CHECK(awake(world, fixed), "static spheres never sleep");
		SphereBody before{}, after{};
		CHECK(world.getSphere(id, before), "read sleeping sphere");
		CHECK(before.velocity == (std::array<float, 3>{0.0f, 0.0f, 0.0f}) && before.position[1] == radius,
			"sleeping sphere rests on the floor with zero velocity");
		const std::uint64_t ticks = world.stepCount();
		CHECK(stepTimes(world, 50) && world.getSphere(id, after), "steps while asleep");
		CHECK(after.position == before.position && after.velocity == before.velocity && asleep(world, id),
			"sleeping sphere is not integrated");
		CHECK(world.stepCount() == ticks + 50, "steps still advance the tick while asleep");

		SimulationWorld exact(1, dt, gravity, 1, 0.0f, 0.0f, sleepOn);
		const BodyId restingId = exact.addSphere(resting(0.0f));
		CHECK(stepTimes(exact, requiredSteps - 1) && awake(exact, restingId), "not asleep before requiredSteps");
		CHECK(stepTimes(exact, 1) && asleep(exact, restingId), "asleep after exactly requiredSteps");
	}

	// Speed above the threshold resets the quiet counter.
	{
		SimulationWorld world(1, dt, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, sleepOn);
		const BodyId id = world.addSphere({{0.0f, 2.0f, 0.0f}, {0.06f, 0.0f, 0.0f}, radius});
		CHECK(stepTimes(world, 100) && awake(world, id), "sphere above threshold stays awake");
		CHECK(world.setSphereVelocity(id, {0.05f, 0.0f, 0.0f}), "set velocity at threshold");
		CHECK(stepTimes(world, requiredSteps) && asleep(world, id), "speed at the threshold counts as quiet");
	}

	// Each command wake trigger.
	{
		SimulationWorld world(1, dt, gravity, 1, 0.0f, 0.0f, sleepOn);
		BodyId id = invalidBodyId;
		CHECK(sleepingOnFloor(world, 0.0f, id), "setup asleep");
		CHECK(!world.setSphereVelocity(id, {std::numeric_limits<float>::infinity(), 0.0f, 0.0f}) && asleep(world, id),
			"failed command does not wake");
		CHECK(world.setSphereVelocity(id, {0.0f, 0.0f, 0.0f}) && awake(world, id), "setSphereVelocity wakes");
		CHECK(stepTimes(world, requiredSteps) && asleep(world, id), "asleep again");
		CHECK(world.applySphereImpulse(id, {1.0f, 0.0f, 0.0f}) && awake(world, id), "applySphereImpulse wakes");
		CHECK(world.setSphereVelocity(id, {}) && stepTimes(world, requiredSteps) && asleep(world, id), "asleep again");
		CHECK(world.applySphereForceForStep(id, {0.0f, 1.0f, 0.0f}) && awake(world, id), "applySphereForceForStep wakes");
		SphereBody body{};
		CHECK(world.getSphere(id, body) && body.velocity[1] > 0.0f, "force applied to woken sphere");
		CHECK(world.setSphereVelocity(id, {}) && stepTimes(world, requiredSteps + 1) && asleep(world, id), "asleep again");
		CHECK(world.setSpherePosition(id, {0.0f, 3.0f, 0.0f}) && awake(world, id), "setSpherePosition wakes");
		CHECK(world.step() && world.getSphere(id, body) && body.position[1] < 3.0f, "teleported sphere falls");
	}

	// Contact with an awake dynamic sphere wakes a sleeping sphere.
	{
		SimulationWorld world(2, dt, gravity, 2, 0.0f, 0.0f, sleepOn);
		BodyId sleeper = invalidBodyId;
		CHECK(sleepingOnFloor(world, 0.0f, sleeper), "setup asleep");
		const BodyId mover = world.addSphere({{-3.0f, radius, 0.0f}, {3.0f, 0.0f, 0.0f}, radius});
		CHECK(mover != invalidBodyId && asleep(world, sleeper), "distant add does not wake");
		bool woke = false;
		for (int index = 0; index < 120 && !woke; ++index) {
			CHECK(world.step(), "step succeeds");
			woke = awake(world, sleeper);
		}
		SphereBody body{};
		CHECK(woke && world.getSphere(sleeper, body) && body.velocity[0] > 0.0f, "hit sphere wakes and moves");

		// A static sphere touching a sleeper does not wake it during a step.
		SimulationWorld still(2, dt, gravity, 1, 0.0f, 0.0f, sleepOn);
		const BodyId wall = still.addSphere({{2.0f * radius, radius, 0.0f}, {}, radius, true});
		BodyId other = invalidBodyId;
		CHECK(wall != invalidBodyId && sleepingOnFloor(still, 0.0f, other), "sleeps while touching a static sphere");
		CHECK(stepTimes(still, 20) && asleep(still, other), "touching static sphere leaves sleeper asleep");
	}

	// Removing a static box or static sphere a sleeper rests on wakes it.
	{
		SimulationWorld world(4, dt, gravity, 2, 0.0f, 0.0f, sleepOn);
		const BodyId box = world.addStaticBox({{-1.0f, 0.0f, -1.0f}, {1.0f, 1.0f, 1.0f}});
		const BodyId onBox = world.addSphere({{0.0f, 1.0f + radius, 0.0f}, {}, radius});
		const BodyId pillar = world.addSphere({{5.0f, 1.0f, 0.0f}, {}, 1.0f, true});
		const BodyId onPillar = world.addSphere({{5.0f, 2.0f + radius, 0.0f}, {}, radius});
		CHECK(box != invalidBodyId && onBox != invalidBodyId && pillar != invalidBodyId && onPillar != invalidBodyId, "setup");
		CHECK(stepTimes(world, requiredSteps) && asleep(world, onBox) && asleep(world, onPillar), "both rest asleep");
		CHECK(world.removeStaticBox(box) && awake(world, onBox) && asleep(world, onPillar), "box removal wakes only its sleeper");
		CHECK(world.removeSphere(pillar) && awake(world, onPillar), "static sphere removal wakes its sleeper");
		SphereBody body{};
		CHECK(world.step() && world.getSphere(onBox, body) && body.position[1] < 1.0f + radius, "unsupported sphere falls");
	}

	// Removing a sleeping body, and removing during iteration over a snapshot while others sleep.
	{
		constexpr std::size_t count = 8;
		SimulationWorld world(count + 1, dt, gravity, 1, 0.0f, 0.0f, sleepOn);
		std::vector<BodyId> ids;
		for (std::size_t index = 0; index < count; ++index) ids.push_back(world.addSphere(resting(3.0f * index)));
		CHECK(stepTimes(world, requiredSteps), "settle");
		for (BodyId id : ids) CHECK(asleep(world, id), "all asleep");
		const BodyId mover = world.addSphere({{0.0f, 5.0f, 20.0f}, {0.0f, 0.0f, 1.0f}, radius});
		CHECK(world.removeSphere(ids[3]) && world.bodyCount() == count, "remove sleeping sphere");
		bool sleeping = false;
		CHECK(!world.isSphereSleeping(ids[3], sleeping), "removed sphere no longer queryable");

		std::vector<SphereSnapshot> snapshot(world.bodyCount());
		std::size_t total = 0;
		CHECK(world.copySpheres(snapshot.data(), snapshot.size(), total) && total == snapshot.size(), "snapshot");
		for (const SphereSnapshot& entry : snapshot) {
			if (entry.id == ids[0] || entry.id == ids[4] || entry.id == mover) CHECK(world.removeSphere(entry.id), "remove during iteration");
		}
		CHECK(world.bodyCount() == count - 3, "removed during iteration");
		for (BodyId id : {ids[1], ids[2], ids[5], ids[6], ids[7]}) CHECK(asleep(world, id), "non-touching sleepers stay asleep");
		CHECK(stepTimes(world, 5), "step after removal");
		for (BodyId id : {ids[1], ids[2], ids[5], ids[6], ids[7]}) CHECK(asleep(world, id), "still asleep after steps");
	}

	// A failed step leaves sleep state and quiet counters unchanged.
	{
		SimulationWorld world(3, 0.25f, {0.0f, -8.0f, 0.0f}, 1, 0.0f, 0.0f, {true, 0.05f, 4});
		const BodyId sleeper = world.addSphere(resting(0.0f));
		CHECK(stepTimes(world, 4) && asleep(world, sleeper), "setup asleep");
		const BodyId counting = world.addSphere(resting(5.0f));
		CHECK(stepTimes(world, 2) && awake(world, counting), "two quiet steps counted");
		const BodyId failing = world.addSphere({{3.0e38f, 10.0f, 0.0f}, {3.0e38f, 0.0f, 0.0f}, radius});
		const std::uint64_t ticks = world.stepCount();
		CHECK(!world.step() && world.stepCount() == ticks, "step fails on overflow");
		CHECK(asleep(world, sleeper) && awake(world, counting) && awake(world, failing), "failed step keeps sleep state");
		CHECK(world.removeSphere(failing) && asleep(world, sleeper), "remove failing sphere");
		CHECK(stepTimes(world, 1) && awake(world, counting), "counter not advanced by the failed step");
		CHECK(stepTimes(world, 1) && asleep(world, counting), "counter resumes from its pre-failure value");
	}

	// Two worlds running the same command sequence produce identical snapshots and sleep states.
	{
		auto run = [](std::vector<SphereSnapshot>& frames, std::vector<bool>& states) {
			SimulationWorld world(16, dt, gravity, 4, 0.2f, 0.5f, sleepOn);
			std::vector<BodyId> ids;
			world.addStaticBox({{2.0f, 0.0f, -1.0f}, {3.0f, 0.5f, 1.0f}});
			for (int index = 0; index < 10; ++index)
				ids.push_back(world.addSphere({{0.6f * index, 1.0f + 0.7f * index, 0.1f * (index % 3)}, {}, 0.25f}));
			for (int tick = 0; tick < 400; ++tick) {
				if (tick == 150) world.applySphereImpulse(ids[2], {0.5f, 0.0f, 0.0f});
				if (tick == 250) world.setSpherePosition(ids[7], {0.0f, 2.0f, 0.0f});
				if (tick == 300) world.removeSphere(ids[4]);
				if (!world.step()) return false;
				std::vector<SphereSnapshot> snapshot(world.bodyCount());
				std::size_t total = 0;
				if (!world.copySpheres(snapshot.data(), snapshot.size(), total)) return false;
				snapshot.resize(total);
				for (const SphereSnapshot& entry : snapshot) {
					bool sleeping = false;
					if (!world.isSphereSleeping(entry.id, sleeping)) return false;
					frames.push_back(entry);
					states.push_back(sleeping);
				}
			}
			return true;
		};
		std::vector<SphereSnapshot> firstFrames, secondFrames;
		std::vector<bool> firstStates, secondStates;
		CHECK(run(firstFrames, firstStates) && run(secondFrames, secondStates), "both runs succeed");
		CHECK(firstFrames.size() == secondFrames.size() && firstStates == secondStates, "identical sleep states");
		for (std::size_t index = 0; index < firstFrames.size(); ++index)
			CHECK(sameBytes(firstFrames[index], secondFrames[index]), "identical snapshots");
		bool anySlept = false;
		for (bool state : firstStates) anySlept = anySlept || state;
		CHECK(anySlept, "determinism scene exercises sleeping");
	}

	// Replay versions 1 and 2 cannot represent sleeping: sleeping-enabled logs are rejected,
	// and disabled logs keep writing and reading as before.
	{
		using namespace simulation_replay;
		Log log;
		log.configuration = {2, 0.25f, {0.0f, -8.0f, 0.0f}, 1, 0.0f, 0.0f};
		Event add; add.action = Action::Add; add.tick = 0; add.id = 1; add.body = resting(0.0f);
		Event step; step.action = Action::Step; step.tick = 0; step.success = true;
		log.events = {add, step};
		std::string text;
		std::vector<Frame> frames;
		CHECK(write(log, text) && replay(log, frames) && frames.size() == 2, "disabled log writes");
		Log decoded;
		CHECK(read(text, decoded) && !decoded.configuration.sleep.enabled && decoded.version == 1, "v1 log reads");
		log.version = 2;
		std::string v2;
		CHECK(write(log, v2) && read(v2, decoded) && decoded.version == 2, "v2 log reads");
		log.version = 1;
		log.configuration.sleep = sleepOn;
		std::string rejected = "unchanged";
		std::vector<Frame> rejectedFrames(1);
		CHECK(!write(log, rejected) && rejected == "unchanged", "sleeping log is not written");
		CHECK(!replay(log, rejectedFrames) && rejectedFrames.size() == 1, "sleeping log is not replayed");
	}

	std::cout << "simulation sleeping tests passed\n";
	return 0;
}
