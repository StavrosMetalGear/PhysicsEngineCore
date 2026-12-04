#include "experimental/SimulationWorld.h"
#include "physics/Broadphase.h"
#include "physics/Narrowphase.h"
#include "physics/Sphere.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

// Demonstrates the concrete reasons the include/physics Broadphase and Narrowphase classes are not
// used inside SimulationWorld::step(). The headers are used unchanged; nothing here works around
// them. See experimental/PHASE17_DESIGN.md, "Shared collision helpers in step()".

using namespace physics::experimental;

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

AABB sphereBounds(const SphereBody& body)
{
	AABB box{};
	for (std::size_t axis = 0; axis < 3; ++axis) {
		box.min[axis] = body.position[axis] - body.radius;
		box.max[axis] = body.position[axis] + body.radius;
	}
	return box;
}

bool hasPair(const std::vector<std::pair<int, int>>& pairs, int a, int b)
{
	return std::any_of(pairs.begin(), pairs.end(), [a, b](const std::pair<int, int>& p) {
		return (p.first == a && p.second == b) || (p.first == b && p.second == a);
	});
}

}

int main()
{
	// 1. Broadphase::computePairs allocates on every call, also in steady state with unchanged
	// objects (it copies the object list and builds a new result vector each time).
	{
		Broadphase broadphase;
		for (int id = 0; id < 16; ++id) {
			const float x = static_cast<float>(id) * 0.75f;
			broadphase.addObject(id, {{x, 0.0f, 0.0f}, {x + 1.0f, 1.0f, 1.0f}});
		}
		const std::size_t pairCount = broadphase.computePairs().size(); // warm-up call
		for (int call = 0; call < 3; ++call) {
			const std::uint64_t before = allocationCount;
			const std::vector<std::pair<int, int>> pairs = broadphase.computePairs();
			const std::uint64_t allocations = allocationCount - before;
			CHECK(pairs.size() == pairCount, "computePairs result is stable");
			CHECK(allocations > 0, "computePairs call " << call << " allocated " << allocations << " times");
			std::cout << "Broadphase::computePairs steady-state call " << call << ": " << allocations <<
				" operator new calls for " << pairs.size() << " pairs\n";
		}
	}

	// 2. A pair list computed once from pass-start bounds misses a contact that brute force creates
	// and resolves later in the same pass. Scene: the earlier-row displacement scene of
	// test_simulation_broadphase_differential. Bodies 0 and 1 are static; resolving (0, 2) pushes
	// sphere 2 into sphere 1, and brute force then resolves the later pair (1, 2).
	{
		const SphereBody a{{0.0f, 2.0f, 0.0f}, {}, 0.5f, true};
		const SphereBody b{{2.3f, 2.0f, 0.0f}, {}, 0.5f, true};
		const SphereBody c{{0.9f, 2.0f, 0.0f}, {}, 0.7f};
		// Zero gravity and zero velocity: pass-start positions equal the initial positions.
		Broadphase broadphase;
		broadphase.addObject(0, sphereBounds(a));
		broadphase.addObject(1, sphereBounds(b));
		broadphase.addObject(2, sphereBounds(c));
		const std::vector<std::pair<int, int>> pairs = broadphase.computePairs();
		CHECK(hasPair(pairs, 0, 2), "pass-start pair list contains (0, 2)");
		CHECK(!hasPair(pairs, 1, 2), "pass-start pair list does not contain (1, 2)");

		// Resolving only the listed pair (0, 2): a world containing just those two bodies.
		SimulationWorld listed(2, 0.125f, {0.0f, 0.0f, 0.0f});
		CHECK(listed.addSphere(a) && listed.addSphere(c), "listed-pair bodies added");
		CHECK(listed.step(), "listed-pair step");
		SphereBody afterListed{};
		CHECK(listed.getSphere(2, afterListed), "listed-pair sphere present");
		CHECK(Sphere({afterListed.position, afterListed.radius}).intersects(Sphere{b.position, b.radius}),
			"after (0, 2) sphere 2 overlaps sphere 1, a pair absent from the list");

		// Brute force resolves the created (1, 2) contact in the same pass.
		SimulationWorld brute(3, 0.125f, {0.0f, 0.0f, 0.0f});
		CHECK(brute.addSphere(a) && brute.addSphere(b) && brute.addSphere(c), "brute bodies added");
		CHECK(brute.step(), "brute step");
		SphereBody afterBrute{};
		CHECK(brute.getSphere(3, afterBrute), "brute sphere present");
		CHECK(afterBrute.position[0] < 1.15f && afterListed.position[0] >= 1.15f,
			"brute force moved sphere 2 to x=" << afterBrute.position[0] << "; the pass-start pair list leaves it at x=" <<
			afterListed.position[0]);
		std::cout << "Frozen pair list: sphere 2 x=" << afterListed.position[0] << " (list) vs " <<
			afterBrute.position[0] << " (brute force)\n";
	}

	// 3. Narrowphase returns only a boolean (no normal, depth or response) and has no default
	// registrations: two overlapping spheres are reported as not colliding until a function is
	// registered by the caller.
	{
		static_assert(std::is_same<Narrowphase::ContactResult, bool>::value, "Narrowphase result is a boolean");
		Narrowphase narrowphase;
		const Shape first{ShapeType::Sphere, Sphere{{0.0f, 0.0f, 0.0f}, 1.0f}};
		const Shape second{ShapeType::Sphere, Sphere{{0.5f, 0.0f, 0.0f}, 1.0f}};
		std::cerr << "(expected diagnostic from Narrowphase::test follows)\n";
		CHECK(!narrowphase.test(first, second), "unregistered Narrowphase reports overlapping spheres as not colliding");
		narrowphase.registerFunc(ShapeType::Sphere, ShapeType::Sphere, [](const Shape& x, const Shape& y) {
			return std::get<Sphere>(x.data).intersects(std::get<Sphere>(y.data));
		});
		CHECK(narrowphase.test(first, second), "registered Narrowphase reports the overlap");
	}

	std::cout << "Shared collision limits demonstrated.\n";
	return 0;
}
