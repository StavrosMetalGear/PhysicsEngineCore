#include "examples/simulation_replay.h"
#include "experimental/SimulationWorld.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

constexpr BroadphaseConfiguration broadphaseOn{true};

// Deterministic 64-bit LCG; standard distributions are implementation-defined.
class Lcg {
public:
	explicit Lcg(std::uint64_t seed) : state_(seed) {}
	float uniform(float low, float high)
	{
		state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
		const float unit = static_cast<float>(state_ >> 40) / static_cast<float>(1ULL << 24);
		return low + (high - low) * unit;
	}
	unsigned int below(unsigned int limit) { return static_cast<unsigned int>(uniform(0.0f, 1.0f) * limit) % limit; }

private:
	std::uint64_t state_;
};

struct WorldPair {
	SimulationWorld& brute;
	SimulationWorld& sweep;
};

// Exact bitwise comparison of every sphere (ID, position, velocity, radius, mass, static flag),
// sleep state, box list and step count.
bool identical(const SimulationWorld& brute, const SimulationWorld& sweep, std::string& reason)
{
	if (brute.stepCount() != sweep.stepCount()) { reason = "stepCount differs"; return false; }
	if (brute.bodyCount() != sweep.bodyCount()) { reason = "bodyCount differs"; return false; }
	std::size_t bruteTotal = 0;
	std::size_t sweepTotal = 0;
	std::vector<SphereSnapshot> a(brute.configuration().capacity);
	std::vector<SphereSnapshot> b(sweep.configuration().capacity);
	if (!brute.copySpheres(a.data(), a.size(), bruteTotal) || !sweep.copySpheres(b.data(), b.size(), sweepTotal) ||
		bruteTotal != sweepTotal) { reason = "sphere count differs"; return false; }
	for (std::size_t index = 0; index < bruteTotal; ++index) {
		const SphereSnapshot& x = a[index];
		const SphereSnapshot& y = b[index];
		if (x.id != y.id || x.body.isStatic != y.body.isStatic ||
			std::memcmp(x.body.position.data(), y.body.position.data(), sizeof(float) * 3) != 0 ||
			std::memcmp(x.body.velocity.data(), y.body.velocity.data(), sizeof(float) * 3) != 0 ||
			std::memcmp(&x.body.radius, &y.body.radius, sizeof(float)) != 0 ||
			std::memcmp(&x.body.mass, &y.body.mass, sizeof(float)) != 0) {
			reason = "sphere " + std::to_string(x.id) + " differs";
			return false;
		}
		bool sleepA = false;
		bool sleepB = false;
		if (!brute.isSphereSleeping(x.id, sleepA) || !sweep.isSphereSleeping(y.id, sleepB) || sleepA != sleepB) {
			reason = "sleep state of sphere " + std::to_string(x.id) + " differs";
			return false;
		}
	}
	std::size_t bruteBoxes = 0;
	std::size_t sweepBoxes = 0;
	if (!brute.copyStaticBoxes(nullptr, 0, bruteBoxes) || !sweep.copyStaticBoxes(nullptr, 0, sweepBoxes) ||
		bruteBoxes != sweepBoxes) { reason = "box count differs"; return false; }
	return true;
}

// Runs the same command sequence on both worlds and compares after setup and after every step.
// `commands(world, step)` is applied to each world before that step and must be deterministic.
bool runDifferential(const char* name, SimulationWorld& brute, SimulationWorld& sweep, unsigned int steps,
	const std::function<void(SimulationWorld&, unsigned int)>& commands, std::uint64_t& contactsSeen)
{
	std::string reason;
	if (!identical(brute, sweep, reason)) { std::cerr << name << " after setup: " << reason << '\n'; return false; }
	std::vector<SphereOverlapPair> pairs(brute.configuration().capacity * 4);
	for (unsigned int step = 0; step < steps; ++step) {
		if (commands) { commands(brute, step); commands(sweep, step); }
		const bool bruteOk = brute.step();
		const bool sweepOk = sweep.step();
		if (bruteOk != sweepOk || !bruteOk) {
			std::cerr << name << " step " << step << ": step result brute=" << bruteOk << " sweep=" << sweepOk << '\n';
			return false;
		}
		if (!identical(brute, sweep, reason)) { std::cerr << name << " step " << step << ": " << reason << '\n'; return false; }
		std::size_t overlapping = 0;
		if (brute.querySpherePairs(pairs.data(), pairs.size(), overlapping)) contactsSeen += overlapping;
	}
	return true;
}

}

int main()
{
	// Default configuration keeps brute force.
	{
		SimulationWorld world(1, 0.125f, {0.0f, 0.0f, 0.0f});
		CHECK(!world.configuration().broadphase.enabled, "broadphase disabled by default");
		SimulationWorld enabled(1, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, broadphaseOn);
		CHECK(enabled.configuration().broadphase.enabled, "configuration reports broadphase");
	}

	// test_simulation_pair_order scene: resolving (a, b) creates the later contact (b, c) in the
	// same pass. The broadphase world must resolve it exactly like the brute-force loop.
	for (unsigned int iterations : {1u, 2u}) {
		SimulationWorld brute(3, 0.125f, {0.0f, 0.0f, 0.0f}, iterations);
		SimulationWorld sweep(3, 0.125f, {0.0f, 0.0f, 0.0f}, iterations, 0.0f, 0.0f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			CHECK(world->addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f, true}) &&
				world->addSphere({{0.75f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f}) &&
				world->addSphere({{1.9375f, 2.0f, 0.0f}, {}, 0.5f, true}), "pair-order bodies added");
		}
		std::uint64_t contacts = 0;
		CHECK(runDifferential("pair_order", brute, sweep, 8, nullptr, contacts), "pair-order scene identical");
		SphereBody b{};
		CHECK(sweep.getSphere(2, b), "pair-order sphere present");
		std::cout << "pair_order iterations=" << iterations << " final b.x=" << b.position[0] << '\n';
	}

	// Row re-gather: resolving (0, 1) moves sphere 0 into sphere 2, which its pass-start bounds
	// did not reach. A candidate row frozen before the move would miss (0, 2).
	{
		SimulationWorld brute(3, 0.125f, {0.0f, 0.0f, 0.0f});
		SimulationWorld sweep(3, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			CHECK(world->addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f}) &&
				world->addSphere({{-0.5f, 2.0f, 0.0f}, {}, 0.5f, true}) &&
				world->addSphere({{1.3f, 2.0f, 0.0f}, {}, 0.5f, true}), "re-gather bodies added");
		}
		CHECK(brute.step() && sweep.step(), "re-gather step");
		std::string reason;
		CHECK(identical(brute, sweep, reason), "re-gather scene identical: " << reason);
		SphereBody moved{};
		CHECK(brute.getSphere(1, moved) && moved.position[0] < 0.45f, "brute force resolved the created (0, 2) contact");
	}

	// Earlier-row displacement: row 0 pushes sphere 2 into static sphere 1; the pair (1, 2) is in a
	// later row and its pass-start bounds do not overlap, so the gather must be widened.
	{
		SimulationWorld brute(3, 0.125f, {0.0f, 0.0f, 0.0f});
		SimulationWorld sweep(3, 0.125f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			CHECK(world->addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f, true}) &&
				world->addSphere({{2.3f, 2.0f, 0.0f}, {}, 0.5f, true}) &&
				world->addSphere({{0.9f, 2.0f, 0.0f}, {}, 0.7f}), "displacement bodies added");
		}
		CHECK(brute.step() && sweep.step(), "displacement step");
		std::string reason;
		CHECK(identical(brute, sweep, reason), "displacement scene identical: " << reason);
		SphereBody pushed{};
		CHECK(brute.getSphere(3, pushed) && pushed.position[0] < 1.15f, "brute force resolved the later-row (1, 2) contact");
	}

	std::uint64_t contacts = 0;

	// Seeded scene 1: 96 dynamic spheres with mixed radii and masses plus 16 static spheres,
	// falling into a bounded pile; 4 iterations, restitution. 300 steps.
	{
		const std::size_t capacity = 112;
		SimulationWorld brute(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 4, 0.3f, 0.5f);
		SimulationWorld sweep(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 4, 0.3f, 0.5f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			Lcg random(0xB0A0D001ULL);
			for (int index = 0; index < 16; ++index) {
				CHECK(world->addSphere({{random.uniform(0.0f, 6.0f), random.uniform(0.3f, 1.0f), random.uniform(0.0f, 6.0f)},
					{}, random.uniform(0.3f, 0.8f), true}), "static sphere added");
			}
			for (int index = 0; index < 96; ++index) {
				CHECK(world->addSphere({{random.uniform(0.0f, 6.0f), random.uniform(1.0f, 8.0f), random.uniform(0.0f, 6.0f)},
					{random.uniform(-5.0f, 5.0f), random.uniform(-5.0f, 5.0f), random.uniform(-5.0f, 5.0f)},
					random.uniform(0.2f, 0.6f), false, random.uniform(0.25f, 4.0f)}), "dynamic sphere added");
			}
		}
		CHECK(runDifferential("seed_1_pile", brute, sweep, 300, nullptr, contacts), "seeded pile identical");
	}

	// Seeded scene 2: 128 heavily overlapping spheres with very mixed radii (0.05 to 2 m) in a tight
	// cluster among static boxes; 8 iterations so corrections cascade within each pass. 200 steps.
	{
		const std::size_t capacity = 140;
		SimulationWorld brute(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 8, 0.1f, 0.2f);
		SimulationWorld sweep(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 8, 0.1f, 0.2f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			Lcg random(0xB0A0D002ULL);
			for (int index = 0; index < 12; ++index) {
				const float x = random.uniform(-4.0f, 4.0f);
				const float z = random.uniform(-4.0f, 4.0f);
				CHECK(world->addStaticBox({{x - 0.5f, 0.0f, z - 0.5f}, {x + 0.5f, random.uniform(0.5f, 2.0f), z + 0.5f}}),
					"static box added");
			}
			for (int index = 0; index < 128; ++index) {
				const bool large = random.below(8) == 0;
				CHECK(world->addSphere({{random.uniform(-3.0f, 3.0f), random.uniform(0.5f, 5.0f), random.uniform(-3.0f, 3.0f)},
					{random.uniform(-2.0f, 2.0f), 0.0f, random.uniform(-2.0f, 2.0f)},
					large ? random.uniform(1.0f, 2.0f) : random.uniform(0.05f, 0.5f), false, random.uniform(0.1f, 10.0f)}),
					"cluster sphere added");
			}
		}
		CHECK(runDifferential("seed_2_cluster", brute, sweep, 200, nullptr, contacts), "seeded cluster identical");
	}

	// Seeded scene 3: 80 spheres with sleeping enabled and host commands between steps (impulses,
	// teleports, removal and re-adding), so sleeping bodies and woken bodies pass through the
	// candidate pass. 250 steps.
	{
		const std::size_t capacity = 96;
		const SleepConfiguration sleepOn{true, 0.2f, 5};
		SimulationWorld brute(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 4, 0.0f, 0.0f, sleepOn);
		SimulationWorld sweep(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 4, 0.0f, 0.0f, sleepOn, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			Lcg random(0xB0A0D003ULL);
			for (int index = 0; index < 80; ++index) {
				CHECK(world->addSphere({{random.uniform(0.0f, 5.0f), random.uniform(0.5f, 4.0f), random.uniform(0.0f, 5.0f)},
					{}, random.uniform(0.25f, 0.5f), index % 10 == 0, random.uniform(0.5f, 2.0f)}), "sleep scene sphere added");
			}
		}
		std::uint64_t sleepingObservations = 0;
		const auto commands = [&sleepingObservations, capacity](SimulationWorld& world, unsigned int step) {
			std::vector<SphereSnapshot> current(capacity);
			std::size_t count = 0;
			if (world.copySpheres(current.data(), current.size(), count)) {
				for (std::size_t index = 0; index < count; ++index) {
					bool sleeping = false;
					if (world.isSphereSleeping(current[index].id, sleeping) && sleeping) ++sleepingObservations;
				}
			}
			Lcg random(0xC0DE0000ULL + step);
			if (step % 37 == 20) world.applySphereImpulse(2 + random.below(78), {random.uniform(-3.0f, 3.0f), 4.0f, 0.0f});
			if (step % 53 == 30) world.setSpherePosition(2 + random.below(78), {random.uniform(0.0f, 5.0f), 3.0f, random.uniform(0.0f, 5.0f)});
			if (step == 120) world.removeSphere(15);
			if (step == 140) world.addSphere({{2.5f, 6.0f, 2.5f}, {0.0f, -2.0f, 0.0f}, 0.6f, false, 3.0f});
		};
		CHECK(runDifferential("seed_3_sleeping", brute, sweep, 250, commands, contacts), "seeded sleeping scene identical");
		CHECK(sleepingObservations > 100, "sleep scene exercises sleeping bodies (" << sleepingObservations << ")");
	}

	// Seeded scene 4: 64 spheres far from the origin (x and z near 1e5 m), where float spacing is
	// coarse, to exercise the outward-widened bounds. 200 steps.
	{
		const std::size_t capacity = 64;
		SimulationWorld brute(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 4, 0.2f, 0.5f);
		SimulationWorld sweep(capacity, 1.0f / 60.0f, {0.0f, -9.81f, 0.0f}, 4, 0.2f, 0.5f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			Lcg random(0xB0A0D004ULL);
			for (int index = 0; index < 64; ++index) {
				const bool isStatic = index % 16 == 0;
				const std::array<float, 3> position{100000.0f + random.uniform(0.0f, 4.0f), random.uniform(0.5f, 6.0f),
					-100000.0f + random.uniform(0.0f, 4.0f)};
				const std::array<float, 3> velocity{random.uniform(-1.0f, 1.0f), 0.0f, random.uniform(-1.0f, 1.0f)};
				const float radius = random.uniform(0.3f, 0.7f);
				CHECK(world->addSphere({position, isStatic ? std::array<float, 3>{} : velocity, radius, isStatic}),
					"far sphere added");
			}
		}
		CHECK(runDifferential("seed_4_far", brute, sweep, 200, nullptr, contacts), "seeded far scene identical");
	}

	CHECK(contacts > 1000, "randomized scenes produce many overlapping pairs (" << contacts << ")");

	// Replay versions 1 and 2 do not record the contact filter, so broadphase logs are rejected.
	{
		using namespace simulation_replay;
		Log log;
		log.configuration = {2, 0.25f, {0.0f, -8.0f, 0.0f}, 1, 0.0f, 0.0f};
		Event step; step.action = Action::Step; step.tick = 0; step.success = true;
		log.events = {step};
		std::string text;
		std::vector<Frame> frames;
		CHECK(write(log, text) && replay(log, frames), "brute-force log writes");
		Log decoded;
		CHECK(read(text, decoded) && !decoded.configuration.broadphase.enabled, "decoded log is brute force");
		log.configuration.broadphase = broadphaseOn;
		std::string rejected = "unchanged";
		std::vector<Frame> rejectedFrames(1);
		CHECK(!write(log, rejected) && rejected == "unchanged", "broadphase log is not written");
		CHECK(!replay(log, rejectedFrames) && rejectedFrames.size() == 1, "broadphase log is not replayed");
	}

	std::cout << "Simulation broadphase differential checks passed (" << contacts << " overlapping pairs observed).\n";
	return 0;
}
