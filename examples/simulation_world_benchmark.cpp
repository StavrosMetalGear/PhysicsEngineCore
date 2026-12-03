#include "experimental/SimulationWorld.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <new>
#include <string>
#include <vector>

// Repeatable PC workloads for the Phase 17 SimulationWorld (see PERFORMANCE_BASELINE.md,
// "Phase 17 SimulationWorld baseline"). Each workload is built from a fixed seed, stepped a
// fixed number of times, and checked for correctness. Wall time is informational only: CTest
// runs this executable with a small step count as a correctness smoke test and never gates on
// timing.
//
// Each workload runs twice: with the default brute-force contact loop and with the opt-in
// broadphase candidate filter. The broadphase variant must reach the same final checksum as
// brute force; a mismatch is a checkpoint failure.
//
// Usage: simulation_world_benchmark [--steps N] [--repeats R]

namespace {

std::atomic<std::uint64_t> allocationCount{0};

void* countedAllocate(std::size_t size)
{
	allocationCount.fetch_add(1, std::memory_order_relaxed);
	if (size == 0) size = 1;
	if (void* memory = std::malloc(size)) return memory;
	throw std::bad_alloc();
}

}

// Replacement global allocation functions, used only by this benchmark to count calls to
// operator new. Allocations made directly through malloc (for example inside the C runtime)
// are not observed. Aligned (std::align_val_t) overloads are not replaced or counted; nothing
// in SimulationWorld uses over-aligned types.
void* operator new(std::size_t size) { return countedAllocate(size); }
void* operator new[](std::size_t size) { return countedAllocate(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
	try { return countedAllocate(size); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
	try { return countedAllocate(size); } catch (...) { return nullptr; }
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::size_t) noexcept { std::free(memory); }
void operator delete(void* memory, const std::nothrow_t&) noexcept { std::free(memory); }
void operator delete[](void* memory, const std::nothrow_t&) noexcept { std::free(memory); }

namespace {

using namespace physics::experimental;

constexpr float fixedStep = 1.0f / 60.0f;
constexpr std::array<float, 3> gravity{0.0f, -9.81f, 0.0f};
constexpr unsigned int contactIterations = 4;
constexpr float restitution = 0.2f;
constexpr float bounceThreshold = 0.5f;

// Small deterministic generator (64-bit LCG, high bits). Standard library distributions are
// implementation-defined, so they are avoided to keep the workloads identical across builds.
class Lcg {
public:
	explicit Lcg(std::uint64_t seed) : state_(seed) {}
	float uniform(float low, float high)
	{
		state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
		const float unit = static_cast<float>(state_ >> 40) / static_cast<float>(1ULL << 24);
		return low + (high - low) * unit;
	}

private:
	std::uint64_t state_;
};

struct Workload {
	const char* name;
	std::uint64_t seed;
	void (*build)(SimulationWorld&, Lcg&);
	std::size_t capacity;
};

bool addOrFail(BodyId id, bool& ok)
{
	if (id == invalidBodyId) ok = false;
	return ok;
}

bool setupOk = true;

// (a) 64 dynamic spheres in an 8x8 grid falling onto the floor from seeded heights.
void buildFalling(SimulationWorld& world, Lcg& random)
{
	for (int x = 0; x < 8; ++x)
		for (int z = 0; z < 8; ++z) {
			const SphereBody body{{x * 1.5f, random.uniform(1.0f, 6.0f), z * 1.5f},
				{random.uniform(-0.5f, 0.5f), 0.0f, random.uniform(-0.5f, 0.5f)}, 0.5f};
			addOrFail(world.addSphere(body), setupOk);
		}
}

// (b) 256 dynamic spheres in a bounded 16x16 grid (spacing 1 m, radius 0.4 m) with seeded
// velocities, falling among 64 static spheres resting on the floor inside the same bounds.
void buildGrid(SimulationWorld& world, Lcg& random)
{
	for (int x = 0; x < 8; ++x)
		for (int z = 0; z < 8; ++z) {
			const SphereBody body{{x * 2.0f + 0.5f, 0.5f, z * 2.0f + 0.5f}, {0.0f, 0.0f, 0.0f}, 0.5f, true};
			addOrFail(world.addSphere(body), setupOk);
		}
	for (int x = 0; x < 16; ++x)
		for (int z = 0; z < 16; ++z) {
			const SphereBody body{{x * 1.0f, random.uniform(2.0f, 4.0f), z * 1.0f},
				{random.uniform(-1.0f, 1.0f), random.uniform(-1.0f, 1.0f), random.uniform(-1.0f, 1.0f)}, 0.4f,
				false, random.uniform(0.5f, 2.0f)};
			addOrFail(world.addSphere(body), setupOk);
		}
}

// (c) 16 dynamic spheres thrown among 64 static boxes (an 8x8 grid of pillars).
void buildBoxes(SimulationWorld& world, Lcg& random)
{
	for (int x = 0; x < 8; ++x)
		for (int z = 0; z < 8; ++z) {
			const float cx = x * 3.0f;
			const float cz = z * 3.0f;
			const float height = random.uniform(0.5f, 2.0f);
			addOrFail(world.addStaticBox({{cx - 0.5f, 0.0f, cz - 0.5f}, {cx + 0.5f, height, cz + 0.5f}}), setupOk);
		}
	for (int index = 0; index < 16; ++index) {
		const SphereBody body{{random.uniform(1.5f, 19.5f), random.uniform(3.0f, 6.0f), random.uniform(1.5f, 19.5f)},
			{random.uniform(-3.0f, 3.0f), 0.0f, random.uniform(-3.0f, 3.0f)}, 0.4f};
		addOrFail(world.addSphere(body), setupOk);
	}
}

struct RunResult {
	bool ok;
	double totalSeconds;
	std::uint64_t setupAllocations;
	std::uint64_t stepAllocations;
	std::size_t spheres;
	std::size_t boxes;
	double checksum;
};

bool finite3(const std::array<float, 3>& value)
{
	return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

RunResult runOnce(const Workload& workload, std::uint64_t steps, bool broadphase)
{
	RunResult result{false, 0.0, 0, 0, 0, 0, 0.0};
	const std::uint64_t beforeSetup = allocationCount.load();
	SimulationWorld world(workload.capacity, fixedStep, gravity, contactIterations, restitution, bounceThreshold, {},
		BroadphaseConfiguration{broadphase});
	Lcg random(workload.seed);
	setupOk = true;
	workload.build(world, random);
	std::vector<SphereSnapshot> spheres(workload.capacity);
	result.setupAllocations = allocationCount.load() - beforeSetup;
	if (!setupOk) {
		std::cerr << workload.name << ": setup failed to add a body\n";
		return result;
	}

	// Steady state: only step() runs between the two counter reads.
	bool stepsOk = true;
	const std::uint64_t beforeSteps = allocationCount.load();
	const auto start = std::chrono::steady_clock::now();
	for (std::uint64_t index = 0; index < steps; ++index) {
		if (!world.step()) { stepsOk = false; break; }
	}
	const auto stop = std::chrono::steady_clock::now();
	result.stepAllocations = allocationCount.load() - beforeSteps;
	result.totalSeconds = std::chrono::duration<double>(stop - start).count();

	// Correctness checkpoint.
	if (!stepsOk) { std::cerr << workload.name << ": step() failed\n"; return result; }
	if (world.stepCount() != steps) { std::cerr << workload.name << ": stepCount mismatch\n"; return result; }
	std::size_t total = 0;
	if (!world.copySpheres(spheres.data(), spheres.size(), total) || total > spheres.size()) {
		std::cerr << workload.name << ": copySpheres failed\n";
		return result;
	}
	std::size_t boxTotal = 0;
	if (!world.copyStaticBoxes(nullptr, 0, boxTotal)) { std::cerr << workload.name << ": copyStaticBoxes failed\n"; return result; }
	for (std::size_t index = 0; index < total; ++index) {
		const SphereBody& body = spheres[index].body;
		if (!finite3(body.position) || !finite3(body.velocity)) {
			std::cerr << workload.name << ": non-finite state for body " << spheres[index].id << '\n';
			return result;
		}
		if (!body.isStatic && body.position[1] < body.radius) {
			std::cerr << workload.name << ": dynamic body " << spheres[index].id << " below the floor\n";
			return result;
		}
		result.checksum += static_cast<double>(body.position[0]) + body.position[1] + body.position[2];
	}
	result.spheres = total;
	result.boxes = boxTotal;
	result.ok = true;
	return result;
}

bool parseCount(const char* text, std::uint64_t& value)
{
	char* end = nullptr;
	const unsigned long long parsed = std::strtoull(text, &end, 10);
	if (end == text || *end != '\0' || parsed == 0) return false;
	value = parsed;
	return true;
}

}

int main(int argc, char** argv)
{
	std::uint64_t steps = 2000;
	std::uint64_t repeats = 5;
	for (int index = 1; index < argc; ++index) {
		const std::string argument = argv[index];
		if (argument == "--steps" && index + 1 < argc && parseCount(argv[index + 1], steps)) { ++index; continue; }
		if (argument == "--repeats" && index + 1 < argc && parseCount(argv[index + 1], repeats)) { ++index; continue; }
		std::cerr << "usage: simulation_world_benchmark [--steps N] [--repeats R]\n";
		return 2;
	}

	const Workload workloads[] = {
		{"a_falling_64", 0x5EED0001ULL, buildFalling, 64},
		{"b_grid_256_static_64", 0x5EED0002ULL, buildGrid, 320},
		{"c_boxes_16_static_64", 0x5EED0003ULL, buildBoxes, 80},
	};

	std::cout << "SimulationWorld benchmark: dt=" << fixedStep << " s, iterations=" << contactIterations
			  << ", restitution=" << restitution << ", steps=" << steps << ", repeats=" << repeats << '\n';
	std::cout << "Timing is informational only (wall clock, steady_clock); allocation counts are global operator new calls.\n";
	bool allOk = true;
	for (const Workload& workload : workloads) {
		double bruteChecksum = 0.0;
		bool bruteOk = false;
		for (const bool broadphase : {false, true}) {
			const std::string label = std::string(workload.name) + (broadphase ? "_broadphase" : "_brute");
			std::vector<double> times;
			RunResult first{};
			bool workloadOk = true;
			std::uint64_t maxStepAllocations = 0;
			for (std::uint64_t repeat = 0; repeat < repeats; ++repeat) {
				const RunResult result = runOnce(workload, steps, broadphase);
				if (!result.ok) { workloadOk = false; break; }
				if (repeat == 0) first = result;
				else if (result.checksum != first.checksum) {
					std::cerr << label << ": repeat " << repeat << " produced a different final state\n";
					workloadOk = false;
					break;
				}
				maxStepAllocations = std::max(maxStepAllocations, result.stepAllocations);
				times.push_back(result.totalSeconds);
			}
			if (workloadOk && broadphase && (!bruteOk || first.checksum != bruteChecksum)) {
				std::cerr << label << ": final state differs from brute force (or brute force failed)\n";
				workloadOk = false;
			}
			if (!workloadOk) {
				std::cout << label << ": CHECKPOINT FAILED\n";
				allOk = false;
				continue;
			}
			if (!broadphase) { bruteChecksum = first.checksum; bruteOk = true; }
			std::sort(times.begin(), times.end());
			const double median = times[times.size() / 2];
			const double perStepMicros = median * 1.0e6 / static_cast<double>(steps);
			std::cout << std::fixed << std::setprecision(3) << label << ": spheres=" << first.spheres
					  << " boxes=" << first.boxes << " steps=" << steps
					  << " total_ms(min/median/max)=" << times.front() * 1.0e3 << '/' << median * 1.0e3 << '/'
					  << times.back() * 1.0e3 << " per_step_us(median)=" << perStepMicros
					  << " setup_new=" << first.setupAllocations << " steady_state_new(max)=" << maxStepAllocations
					  << " checksum=" << std::setprecision(6) << first.checksum << " checkpoint=PASS\n";
			std::cout.unsetf(std::ios::floatfield);
		}
	}
	return allOk ? 0 : 1;
}
