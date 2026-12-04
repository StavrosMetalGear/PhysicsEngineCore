#include "examples/street_asset.h"
#include "experimental/SimulationWorld.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <new>
#include <string>
#include <vector>

// Differential test for sphere-box candidate filtering under BroadphaseConfiguration{true}:
// brute-force and broadphase worlds run the same scenes and are compared with exact bitwise
// equality of every sphere, sleep state, static box and stepCount after every step. Equality is
// evidence for these scenes with this compiler and machine only, not a proof for all inputs.

using namespace physics::experimental;

#ifndef STREET_SEGMENT_GLB_PATH
#error "STREET_SEGMENT_GLB_PATH must be defined by the build"
#endif

// Global operator new counter for this executable (used around step() calls only).
static std::uint64_t allocationCount = 0;

void* operator new(std::size_t size)
{
	++allocationCount;
	if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
	throw std::bad_alloc();
}
void* operator new[](std::size_t size)
{
	++allocationCount;
	if (void* p = std::malloc(size == 0 ? 1 : size)) return p;
	throw std::bad_alloc();
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
	++allocationCount;
	return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
	++allocationCount;
	return std::malloc(size == 0 ? 1 : size);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

constexpr BroadphaseConfiguration broadphaseOn{true};
constexpr float dt = 1.0f / 60.0f;
constexpr std::array<float, 3> gravity{0.0f, -9.81f, 0.0f};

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

// Exact bitwise comparison of every sphere (ID, position, velocity, radius, mass, static flag),
// sleep state, static box (ID and bounds, in order) and step count.
bool identical(const SimulationWorld& brute, const SimulationWorld& sweep, std::string& reason)
{
	if (brute.stepCount() != sweep.stepCount()) { reason = "stepCount differs"; return false; }
	if (brute.bodyCount() != sweep.bodyCount()) { reason = "bodyCount differs"; return false; }
	const std::size_t capacity = brute.configuration().capacity;
	std::vector<SphereSnapshot> a(capacity);
	std::vector<SphereSnapshot> b(capacity);
	std::size_t bruteTotal = 0;
	std::size_t sweepTotal = 0;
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
	std::vector<BoxSnapshot> boxesA(capacity);
	std::vector<BoxSnapshot> boxesB(capacity);
	std::size_t bruteBoxes = 0;
	std::size_t sweepBoxes = 0;
	if (!brute.copyStaticBoxes(boxesA.data(), boxesA.size(), bruteBoxes) ||
		!sweep.copyStaticBoxes(boxesB.data(), boxesB.size(), sweepBoxes) || bruteBoxes != sweepBoxes) {
		reason = "box count differs";
		return false;
	}
	for (std::size_t index = 0; index < bruteBoxes; ++index) {
		if (boxesA[index].id != boxesB[index].id ||
			std::memcmp(boxesA[index].box.minimum.data(), boxesB[index].box.minimum.data(), sizeof(float) * 3) != 0 ||
			std::memcmp(boxesA[index].box.maximum.data(), boxesB[index].box.maximum.data(), sizeof(float) * 3) != 0) {
			reason = "box " + std::to_string(boxesA[index].id) + " differs";
			return false;
		}
	}
	return true;
}

struct Observed {
	std::uint64_t sphereSphere = 0; // overlapping or touching sphere pairs, summed over steps
	std::uint64_t sphereBox = 0; // overlapping or touching sphere-box pairs, summed over steps
	std::uint64_t sleeping = 0; // sleeping sphere observations, summed over steps
};

void observe(const SimulationWorld& world, Observed& observed)
{
	const std::size_t capacity = world.configuration().capacity;
	std::vector<SphereOverlapPair> pairs(capacity * 4);
	std::size_t count = 0;
	if (world.querySpherePairs(pairs.data(), pairs.size(), count)) observed.sphereSphere += count;
	std::vector<SphereSnapshot> spheres(capacity);
	std::size_t total = 0;
	if (!world.copySpheres(spheres.data(), spheres.size(), total)) return;
	for (std::size_t index = 0; index < total; ++index) {
		std::size_t boxes = 0;
		if (world.queryBoxesSphere(spheres[index].body.position, spheres[index].body.radius, nullptr, 0, boxes))
			observed.sphereBox += boxes;
		bool sleeping = false;
		if (world.isSphereSleeping(spheres[index].id, sleeping) && sleeping) ++observed.sleeping;
	}
}

// Runs the same commands on both worlds and compares after setup and after every step.
// `commands(world, step)` runs before that step on each world and must be deterministic.
// Steady-state operator new calls inside the broadphase world's step() (after `warmup` steps)
// are added to `sweepStepAllocations`.
bool runDifferential(const char* name, SimulationWorld& brute, SimulationWorld& sweep, unsigned int steps,
	const std::function<void(SimulationWorld&, unsigned int)>& commands, Observed& observed,
	std::uint64_t& sweepStepAllocations, unsigned int warmup = 2)
{
	std::string reason;
	if (!identical(brute, sweep, reason)) { std::cerr << name << " after setup: " << reason << '\n'; return false; }
	Observed scene;
	for (unsigned int step = 0; step < steps; ++step) {
		if (commands) { commands(brute, step); commands(sweep, step); }
		const bool bruteOk = brute.step();
		const std::uint64_t before = allocationCount;
		const bool sweepOk = sweep.step();
		if (step >= warmup) sweepStepAllocations += allocationCount - before;
		if (bruteOk != sweepOk || !bruteOk) {
			std::cerr << name << " step " << step << ": step result brute=" << bruteOk << " sweep=" << sweepOk << '\n';
			return false;
		}
		if (!identical(brute, sweep, reason)) { std::cerr << name << " step " << step << ": " << reason << '\n'; return false; }
		observe(brute, scene);
	}
	std::size_t spheres = 0;
	std::size_t boxes = 0;
	brute.copySpheres(nullptr, 0, spheres);
	brute.copyStaticBoxes(nullptr, 0, boxes);
	std::cout << name << ": " << steps << " steps, final " << spheres << " spheres / " << boxes <<
		" boxes, sphere-sphere contacts " << scene.sphereSphere << ", sphere-box contacts " << scene.sphereBox <<
		", sleeping observations " << scene.sleeping << '\n';
	observed.sphereSphere += scene.sphereSphere;
	observed.sphereBox += scene.sphereBox;
	observed.sleeping += scene.sleeping;
	return true;
}

std::vector<StaticBox> gridBoxes(float originX, float originZ, Lcg& random)
{
	std::vector<StaticBox> boxes;
	// 10 x 10 adjacent tiles: every neighbour touches along a seam.
	for (int i = 0; i < 10; ++i) {
		for (int k = 0; k < 10; ++k) {
			const float x = originX + 2.0f * static_cast<float>(i);
			const float z = originZ + 2.0f * static_cast<float>(k);
			boxes.push_back({{x, 0.0f, z}, {x + 2.0f, 0.5f, z + 2.0f}});
		}
	}
	// 16 stacked boxes: a step on a tile with a second box stacked on top of it.
	for (int n = 0; n < 8; ++n) {
		const float x = originX + 1.0f + 2.0f * static_cast<float>(random.below(9));
		const float z = originZ + 1.0f + 2.0f * static_cast<float>(random.below(9));
		boxes.push_back({{x, 0.5f, z}, {x + 1.0f, 1.0f, z + 1.0f}});
		boxes.push_back({{x, 1.0f, z}, {x + 0.5f, 1.5f, z + 0.5f}});
	}
	// Walls on two edges, meeting at a corner.
	boxes.push_back({{originX, 0.5f, originZ}, {originX + 0.5f, 3.0f, originZ + 20.0f}});
	boxes.push_back({{originX, 0.5f, originZ}, {originX + 20.0f, 3.0f, originZ + 0.5f}});
	// Seeded loose boxes, some overlapping each other.
	while (boxes.size() < 132) {
		const float x = originX + random.uniform(1.0f, 18.0f);
		const float z = originZ + random.uniform(1.0f, 18.0f);
		const float w = random.uniform(0.25f, 1.5f);
		const float h = random.uniform(0.25f, 1.5f);
		boxes.push_back({{x, 0.5f, z}, {x + w, 0.5f + h, z + w}});
	}
	return boxes;
}

bool addSeededSpheres(SimulationWorld& world, Lcg& random, int count, float originX, float originZ)
{
	for (int index = 0; index < count; ++index) {
		const bool large = random.below(8) == 0;
		const SphereBody body{{originX + random.uniform(0.5f, 19.5f), random.uniform(1.0f, 8.0f), originZ + random.uniform(0.5f, 19.5f)},
			{random.uniform(-3.0f, 3.0f), random.uniform(-2.0f, 2.0f), random.uniform(-3.0f, 3.0f)},
			large ? random.uniform(0.8f, 1.5f) : random.uniform(0.1f, 0.6f), false, random.uniform(0.2f, 5.0f)};
		if (world.addSphere(body) == invalidBodyId) return false;
	}
	return true;
}

}

int main()
{
	Observed total;
	std::uint64_t sweepStepAllocations = 0;

	// (1) Committed street segment, floor disabled, 40 spheres dropped across the road, the roof,
	// the edges and beyond them; 4 iterations, 240 steps.
	{
		street_asset::StreetAsset asset;
		std::string error;
		CHECK(street_asset::loadStreetAssetFile(STREET_SEGMENT_GLB_PATH, asset, error), "street asset: " << error);
		const std::size_t capacity = asset.collisionBoxes.size() + 40;
		SimulationWorld brute(capacity, dt, gravity, 4, 0.3f, 1.0f, {}, {}, FloorConfiguration{false});
		SimulationWorld sweep(capacity, dt, gravity, 4, 0.3f, 1.0f, {}, broadphaseOn, FloorConfiguration{false});
		for (SimulationWorld* world : {&brute, &sweep}) {
			for (const street_asset::CollisionBox& box : asset.collisionBoxes)
				CHECK(world->addStaticBox(box.box) != invalidBodyId, "street box added");
			const std::array<SphereBody, 8> placed{{
				{{0.0f, 4.0f, 0.0f}, {}, 0.5f},
				{{-3.0f, 11.0f, -8.0f}, {}, 0.5f}, // roof
				{{-5.75f, 12.0f, -10.5f}, {}, 0.6f}, // roof corner
				{{10.2f, 4.0f, 0.0f}, {}, 0.5f}, // road +x edge
				{{0.0f, 4.0f, 3.1f}, {}, 0.5f}, // road +z edge
				{{-10.25f, 5.0f, -2.9f}, {}, 0.45f}, // road corner
				{{12.0f, 4.0f, 0.0f}, {}, 0.5f}, // beyond +x
				{{0.2f, 12.0f, -4.8f}, {}, 0.5f}, // building corner over the road
			}};
			for (const SphereBody& body : placed) CHECK(world->addSphere(body) != invalidBodyId, "street sphere added");
			Lcg random(0x57EE7001ULL);
			for (int index = 0; index < 32; ++index) {
				const SphereBody body{{random.uniform(-13.0f, 13.0f), random.uniform(3.0f, 14.0f), random.uniform(-13.0f, 6.0f)},
					{random.uniform(-1.0f, 1.0f), 0.0f, random.uniform(-1.0f, 1.0f)}, random.uniform(0.2f, 0.7f), false,
					random.uniform(0.5f, 3.0f)};
				CHECK(world->addSphere(body) != invalidBodyId, "seeded street sphere added");
			}
		}
		CHECK(runDifferential("street", brute, sweep, 240, nullptr, total, sweepStepAllocations), "street scene identical");
	}

	// (2) Seeded grid of 132 static boxes (100 adjacent tiles with seams, 16 stacked, 2 walls, loose
	// boxes) with 128 spheres of mixed radii and masses; 8 iterations, restitution, floor enabled.
	{
		const std::size_t capacity = 132 + 128;
		SimulationWorld brute(capacity, dt, gravity, 8, 0.3f, 0.5f);
		SimulationWorld sweep(capacity, dt, gravity, 8, 0.3f, 0.5f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			Lcg random(0xB0B0D002ULL);
			const std::vector<StaticBox> boxes = gridBoxes(-10.0f, -10.0f, random);
			CHECK(boxes.size() >= 128, "grid has at least 128 boxes");
			for (const StaticBox& box : boxes) CHECK(world->addStaticBox(box) != invalidBodyId, "grid box added");
			CHECK(addSeededSpheres(*world, random, 128, -10.0f, -10.0f), "grid spheres added");
		}
		CHECK(runDifferential("grid", brute, sweep, 240, nullptr, total, sweepStepAllocations), "grid scene identical");
	}

	// (3) Sleeping with host commands between steps: impulses, teleports, removing and re-adding
	// static boxes (including tiles under resting spheres) and spheres. 300 steps.
	{
		const std::size_t capacity = 132 + 72;
		const SleepConfiguration sleepOn{true, 0.2f, 5};
		SimulationWorld brute(capacity, dt, gravity, 4, 0.0f, 0.0f, sleepOn);
		SimulationWorld sweep(capacity, dt, gravity, 4, 0.0f, 0.0f, sleepOn, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			Lcg random(0xB0B0D003ULL);
			const std::vector<StaticBox> boxes = gridBoxes(0.0f, 0.0f, random);
			for (const StaticBox& box : boxes) CHECK(world->addStaticBox(box) != invalidBodyId, "sleep box added");
			for (int index = 0; index < 64; ++index) {
				const SphereBody body{{random.uniform(0.5f, 19.5f), random.uniform(2.0f, 6.0f), random.uniform(0.5f, 19.5f)},
					{}, random.uniform(0.25f, 0.6f), false, random.uniform(0.5f, 2.0f)};
				CHECK(world->addSphere(body) != invalidBodyId, "sleep sphere added");
			}
		}
		// Box IDs are 1..132 and sphere IDs 133..196 in both worlds.
		const auto commands = [](SimulationWorld& world, unsigned int step) {
			Lcg random(0xC0DE1000ULL + step);
			if (step % 41 == 25) world.applySphereImpulse(133 + random.below(64), {random.uniform(-3.0f, 3.0f), 4.0f, 0.0f});
			if (step % 59 == 35) world.setSpherePosition(133 + random.below(64), {random.uniform(1.0f, 19.0f), 4.0f, random.uniform(1.0f, 19.0f)});
			if (step >= 100 && step < 112) world.removeStaticBox(1 + 9 * (step - 100)); // tiles under resting spheres
			if (step == 130) {
				for (int n = 0; n < 6; ++n) {
					const float x = 2.0f * static_cast<float>(n);
					world.addStaticBox({{x, 0.0f, 0.0f}, {x + 2.0f, 0.5f, 2.0f}}); // re-added tiles, new IDs
				}
			}
			if (step == 150) world.removeSphere(140);
			if (step == 160) world.addSphere({{10.0f, 6.0f, 10.0f}, {0.0f, -2.0f, 0.0f}, 0.6f, false, 3.0f});
			if (step == 200) world.removeStaticBox(120);
			if (step == 210) world.addStaticBox({{5.0f, 0.5f, 5.0f}, {9.0f, 1.0f, 9.0f}});
		};
		Observed scene;
		CHECK(runDifferential("sleeping_commands", brute, sweep, 300, commands, scene, sweepStepAllocations),
			"sleeping scene identical");
		CHECK(scene.sleeping > 1000, "sleeping scene exercises sleeping bodies (" << scene.sleeping << ")");
		total.sphereSphere += scene.sphereSphere;
		total.sphereBox += scene.sphereBox;
		total.sleeping += scene.sleeping;
	}

	// (4) Grid near 1e5 m (x and z), where float spacing is coarse. 200 steps.
	{
		const std::size_t capacity = 132 + 96;
		SimulationWorld brute(capacity, dt, gravity, 4, 0.2f, 0.5f);
		SimulationWorld sweep(capacity, dt, gravity, 4, 0.2f, 0.5f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			Lcg random(0xB0B0D004ULL);
			const std::vector<StaticBox> boxes = gridBoxes(100000.0f, -100020.0f, random);
			for (const StaticBox& box : boxes) CHECK(world->addStaticBox(box) != invalidBodyId, "far box added");
			CHECK(addSeededSpheres(*world, random, 96, 100000.0f, -100020.0f), "far spheres added");
		}
		CHECK(runDifferential("far_1e5", brute, sweep, 200, nullptr, total, sweepStepAllocations), "far scene identical");
	}

	// (5) Re-gather fixture: box 0 pushes the sphere up into box 1, which the sphere's bounds at its
	// first position did not reach (top 10.8 m vs box 1 bottom 10.95 m). Candidates frozen at the
	// first position would skip box 1. Zero gravity, floor disabled, 1 iteration. 200 steps.
	{
		SimulationWorld brute(3, dt, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, {}, FloorConfiguration{false});
		SimulationWorld sweep(3, dt, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, broadphaseOn, FloorConfiguration{false});
		for (SimulationWorld* world : {&brute, &sweep}) {
			CHECK(world->addStaticBox({{-5.0f, 9.0f, -5.0f}, {5.0f, 10.0f, 5.0f}}) &&
				world->addStaticBox({{-5.0f, 10.95f, -5.0f}, {5.0f, 12.0f, 5.0f}}) &&
				world->addSphere({{0.0f, 10.3f, 0.0f}, {}, 0.5f}), "re-gather bodies added");
		}
		Observed scene;
		CHECK(runDifferential("box_regather", brute, sweep, 200, nullptr, scene, sweepStepAllocations), "re-gather identical");
		SphereBody sphere{};
		CHECK(brute.getSphere(3, sphere) && sphere.position[1] < 10.49f, "brute force resolved the box reached after the move");
		total.sphereBox += scene.sphereBox;
	}

	// (6) Widening fixture: the sphere's exact distance to the box face is 1 + 2^-60 m but rounds to
	// its radius (1 m) in double, so the exact predicate reports touching and brute force removes the
	// approach velocity. Unwidened bounds (x min = 1 - 1 = 0 > box max x = -2^-60) would skip the box.
	{
		SimulationWorld brute(2, 0.5f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f);
		SimulationWorld sweep(2, 0.5f, {0.0f, 0.0f, 0.0f}, 1, 0.0f, 0.0f, {}, broadphaseOn);
		for (SimulationWorld* world : {&brute, &sweep}) {
			CHECK(world->addStaticBox({{-1.0f, 4.0f, -1.0f}, {-0x1p-60f, 6.0f, 1.0f}}) &&
				world->addSphere({{1.25f, 5.0f, 0.0f}, {-0.5f, 0.0f, 0.0f}, 1.0f}), "widening bodies added");
		}
		Observed scene;
		CHECK(runDifferential("box_widening", brute, sweep, 200, nullptr, scene, sweepStepAllocations), "widening identical");
		SphereBody sphere{};
		CHECK(brute.getSphere(2, sphere) && sphere.position[0] == 1.0f && sphere.velocity[0] == 0.0f,
			"brute force treated the rounded touching contact as a contact");
		total.sphereBox += scene.sphereBox;
	}

	CHECK(total.sphereBox > 10000, "scenes produce many sphere-box contacts (" << total.sphereBox << ")");
	CHECK(total.sphereSphere > 100, "scenes produce sphere-sphere contacts (" << total.sphereSphere << ")");
	CHECK(sweepStepAllocations == 0, "broadphase step() made no steady-state operator new calls (" << sweepStepAllocations << ")");

	std::cout << "Simulation box broadphase differential checks passed (sphere-sphere contacts " << total.sphereSphere <<
		", sphere-box contacts " << total.sphereBox << ", steady-state step operator new calls 0).\n";
	return 0;
}
