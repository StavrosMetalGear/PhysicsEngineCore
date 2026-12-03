#include "examples/simulation_box_chunks.h"

#include <iostream>
#include <limits>

using namespace physics::experimental;
using namespace simulation_box_chunks;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

static Chunk makeChunk(float x)
{
	return {{StaticBox{{x, 1, 2}, {x + 1, 3, 3}}, StaticBox{{x, 1, -3}, {x + 1, 3, -2}}}};
}

static bool same(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius && a.mass == b.mass && a.isStatic == b.isStatic;
}

int main()
{
	SimulationWorld world(5, 0.25f, {});
	const SphereBody playerBody{{0, 2, 0}, {1, 0, 0}, 0.5f};
	const BodyId player = world.addSphere(playerBody);
	Chunk first = makeChunk(2), next = makeChunk(6), invalid = makeChunk(10);
	CHECK(player == 1 && load(world, first) == Result::Success && active(world, first), "initial load");
	const auto original = first.ids;
	BoxSnapshot before[2]{}, after[2]{}; std::size_t n = 0, m = 0;
	CHECK(world.copyStaticBoxes(before, 2, n) && n == 2 && before[0].id == original[0] && before[1].id == original[1], "initial insertion order");
	invalid.boxes[1].maximum[0] = invalid.boxes[1].minimum[0];
	CHECK(transition(world, first, invalid) == Result::InvalidGeometry && active(world, first) && inactive(invalid), "invalid second rolls back first");
	SphereBody observed{};
	CHECK(world.bodyCount() == 3 && world.stepCount() == 0 && world.getSphere(player, observed) && same(observed, playerBody) &&
		world.copyStaticBoxes(after, 2, m) && m == n && after[0].id == before[0].id && after[1].id == before[1].id &&
		after[0].box.minimum == before[0].box.minimum && after[1].box.maximum == before[1].box.maximum, "failure preserves visible world and active order");
	CHECK(transition(world, first, next) == Result::Success && inactive(first) && active(world, next) && next.ids[0] == 5 && next.ids[1] == 6,
		"successful staging after rollback consumes ID");
	StaticBox box{};
	CHECK(!world.getStaticBox(original[0], box) && !world.getStaticBox(original[1], box) &&
		world.copyStaticBoxes(after, 2, m) && m == 2 && after[0].id == next.ids[0] && after[1].id == next.ids[1], "old IDs stale and replacement order");
	CHECK(transition(world, next, first) == Result::Success && first.ids[0] == 7 && first.ids[1] == 8 &&
		unload(world, first) == Result::Success && unload(world, first) == Result::InvalidMapping && world.bodyCount() == 1, "reload and unload");

	SimulationWorld blocked(5, 0.25f, {});
	Chunk activeChunk = makeChunk(-10), candidate = makeChunk(4);
	const BodyId touching = blocked.addSphere({{3.5f, 2, 2.5f}, {}, 0.5f});
	CHECK(touching && load(blocked, activeChunk) == Result::Success && transition(blocked, activeChunk, candidate) == Result::Blocked &&
		active(blocked, activeChunk) && inactive(candidate) && blocked.bodyCount() == 3 && blocked.stepCount() == 0, "touch blocks transition");
	CHECK(blocked.setSpherePosition(touching, {0, 2, 0}), "move away");
	const BodyId staticBlocker = blocked.addSphere({{4.5f, 2, -3.5f}, {}, 0.5f, true});
	CHECK(staticBlocker && transition(blocked, activeChunk, candidate) == Result::Capacity, "capacity checked before staging");
	CHECK(blocked.removeSphere(staticBlocker), "free capacity");
	CHECK(blocked.copyStaticBoxes(before, 2, n) && blocked.getSphere(touching, observed), "snapshot before failed transition");
	const std::array<float, 3> blockerPosition{4.5f, 2, -3.5f};
	CHECK(blocked.setSpherePosition(touching, blockerPosition) && transition(blocked, activeChunk, candidate) == Result::Blocked &&
		active(blocked, activeChunk) && inactive(candidate) && blocked.bodyCount() == 3 && blocked.stepCount() == 0 &&
		blocked.copyStaticBoxes(after, 2, m) && m == n && after[0].id == before[0].id && after[1].id == before[1].id &&
		blocked.getSphere(touching, observed) && observed.position == blockerPosition, "second box blocked rolls back first");
	CHECK(blocked.setSpherePosition(touching, {0, 2, 0}) && transition(blocked, activeChunk, candidate) == Result::Success &&
		candidate.ids[0] == 6 && candidate.ids[1] == 7, "recover after partial blocked staging");

	SimulationWorld small(4, 0.25f, {});
	Chunk a = makeChunk(10), b = makeChunk(20);
	CHECK(small.addSphere(playerBody) && load(small, a) == Result::Success && transition(small, a, b) == Result::Capacity &&
		active(small, a) && inactive(b) && small.bodyCount() == 3, "capacity preserves active mapping");
	const auto ids = a.ids;
	a.ids[1] = a.ids[0];
	CHECK(!active(small, a) && unload(small, a) == Result::InvalidMapping && transition(small, a, b) == Result::InvalidMapping, "duplicate mapping rejected");
	a.ids = ids;
	a.boxes[0].minimum[0] += 1;
	CHECK(!active(small, a) && unload(small, a) == Result::InvalidMapping, "changed authored geometry rejected");
	a.boxes[0].minimum[0] -= 1;
	SimulationWorld other(5, 0.25f, {});
	CHECK(other.addSphere(playerBody) == 1 && other.addStaticBox(a.boxes[0]) == ids[0] && other.addStaticBox(a.boxes[1]) == ids[1] && !active(other, a) &&
		unload(other, a) == Result::InvalidMapping && transition(other, a, b) == Result::InvalidMapping, "wrong world rejected despite colliding IDs");
	CHECK(small.removeStaticBox(ids[1]) && unload(small, a) == Result::InvalidMapping &&
		small.getStaticBox(ids[0], box) && small.bodyCount() == 2, "stale mapping rejected before removal");
	Chunk malformed = makeChunk(30); malformed.boxes[0].minimum[0] = std::numeric_limits<float>::quiet_NaN();
	CHECK(load(other, malformed) == Result::InvalidGeometry && inactive(malformed) && other.bodyCount() == 3, "nonfinite box rejected");
	malformed = makeChunk(30); malformed.ids[0] = 123;
	CHECK(load(other, malformed) == Result::InvalidMapping && transition(other, malformed, malformed) == Result::InvalidMapping, "dirty mapping and self transition rejected");
	SimulationWorld staticWorld(4, 0.25f, {});
	Chunk staticCandidate = makeChunk(4);
	CHECK(staticWorld.addSphere({{3.5f, 2, 2.5f}, {}, 0.5f, true}) && load(staticWorld, staticCandidate) == Result::Blocked,
		"static spheres also block touching");
	std::cout << "Static box chunk checks passed.\n";
	return 0;
}
