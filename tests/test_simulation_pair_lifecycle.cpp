#include "experimental/SimulationWorld.h"

#include <array>
#include <iostream>
#include <limits>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

namespace {

struct Result {
	std::array<BodyId, 3> removed{};
	BodyId replacement = invalidBodyId;
	std::uint64_t tick = 0;
	std::array<SphereSnapshot, 4> remaining{};
	std::size_t count = 0;
};

bool run(Result& result)
{
	SimulationWorld world(4, 0.125f, {0.0f, 0.0f, 0.0f});
	const BodyId player = world.addSphere({{0.0f, 2.0f, 0.0f}, {}, 1.0f});
	const BodyId a = world.addSphere({{1.5f, 2.0f, 0.0f}, {}, 0.5f, true});
	const BodyId b = world.addSphere({{0.0f, 3.5f, 0.0f}, {}, 0.5f, true});
	const BodyId c = world.addSphere({{-1.5f, 2.0f, 0.0f}, {}, 0.5f, true});
	if (!player || !a || !b || !c || !world.step()) return false;

	SphereOverlapPair pairs[4]{};
	std::size_t count = 0;
	if (!world.querySpherePairs(pairs, 1, count) || count != 3 || world.bodyCount() != 4) return false;
	if (!world.querySpherePairs(pairs, 4, count) || count != 3) return false;
	std::size_t removed = 0;
	for (std::size_t i = 0; i < count; ++i) {
		if (pairs[i].first != player || !world.removeSphere(pairs[i].second)) return false;
		result.removed[removed++] = pairs[i].second;
	}
	if (removed != 3 || world.bodyCount() != 1 || world.removeSphere(pairs[0].second)) return false;
	result.replacement = world.addSphere({{5.0f, 2.0f, 0.0f}, {}, 0.5f, true});
	if (!result.replacement || result.replacement == pairs[0].second || !world.step()) return false;
	result.tick = world.stepCount();
	return world.copySpheres(result.remaining.data(), result.remaining.size(), result.count);
}

bool sameResult(const Result& a, const Result& b)
{
	if (a.removed != b.removed || a.replacement != b.replacement || a.tick != b.tick || a.count != b.count) return false;
	for (std::size_t i = 0; i < a.count; ++i) {
		const SphereSnapshot& x = a.remaining[i];
		const SphereSnapshot& y = b.remaining[i];
		if (x.id != y.id || x.body.position != y.body.position || x.body.velocity != y.body.velocity ||
			x.body.radius != y.body.radius || x.body.isStatic != y.body.isStatic || x.body.mass != y.body.mass) return false;
	}
	return true;
}

}

int main()
{
	Result first{}, replay{};
	CHECK(run(first) && run(replay) && sameResult(first, replay), "same-build host pair processing replay");
	CHECK(first.removed == (std::array<BodyId, 3>{2, 3, 4}) && first.replacement == 5 &&
		first.tick == 2 && first.count == 2 && first.remaining[0].id == 1 && first.remaining[1].id == 5,
		"host removed copied pair results and replacement has fresh id");

	SimulationWorld failed(2, 2.0f, {0.0f, 0.0f, 0.0f});
	const BodyId a = failed.addSphere({{0.0f, 2.0f, 0.0f}, {std::numeric_limits<float>::max(), 0.0f, 0.0f}, 0.5f});
	const BodyId b = failed.addSphere({{1.0f, 2.0f, 0.0f}, {}, 0.5f, true});
	SphereOverlapPair pair{};
	std::size_t count = 0;
	CHECK(a && b && !failed.step() && failed.stepCount() == 0 &&
		failed.querySpherePairs(&pair, 1, count) && count == 1 && pair.first == a && pair.second == b,
		"failed step leaves pre-step overlap visible but is not a successful-tick event");
	std::cout << "Simulation pair lifecycle checks passed.\n";
	return 0;
}
