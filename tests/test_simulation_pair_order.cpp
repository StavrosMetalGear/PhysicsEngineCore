#include "experimental/SimulationWorld.h"

#include <initializer_list>
#include <iostream>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

int main()
{
	for (unsigned int iterations : {1u, 2u}) {
		SimulationWorld world(3, 0.125f, {0.0f, 0.0f, 0.0f}, iterations);
		const BodyId a = world.addSphere({{0.0f, 2.0f, 0.0f}, {}, 0.5f, true});
		const BodyId b = world.addSphere({{0.75f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, 0.5f});
		const BodyId c = world.addSphere({{1.9375f, 2.0f, 0.0f}, {}, 0.5f, true});
		CHECK(a && b && c, "bodies added");
		SphereOverlapPair pairs[3]{};
		std::size_t count = 0;
		CHECK(world.querySpherePairs(pairs, 3, count) && count == 1 && pairs[0].first == a &&
			pairs[0].second == b, "only the first pair initially overlaps");
		CHECK(world.step(), "contact step succeeds");
		SphereBody observed{};
		CHECK(world.getSphere(b, observed) && observed.position[0] == 0.9375f && observed.velocity[0] == 0.0f &&
			world.querySpherePairs(pairs, 3, count) && count == 2 &&
			pairs[0].first == a && pairs[0].second == b &&
			pairs[1].first == b && pairs[1].second == c,
			"first resolution creates a later contact resolved within the same pass");
	}
	std::cout << "Simulation pair-order checks passed.\n";
	return 0;
}
