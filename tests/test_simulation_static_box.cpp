#include "experimental/SimulationWorld.h"
#include "examples/simulation_multi_chunk_guard.h"

#include <cmath>
#include <iostream>
#include <limits>

using namespace physics::experimental;
#define CHECK(x, msg) do { if (!(x)) { std::cerr << "FAIL: " << msg << '\n'; return 1; } } while (false)

static bool near(float a, double b) { return std::abs(static_cast<double>(a) - b) < 1e-5; }
static bool same(const SphereBody& a, const SphereBody& b)
{
	return a.position == b.position && a.velocity == b.velocity && a.radius == b.radius && a.mass == b.mass && a.isStatic == b.isStatic;
}

int main()
{
	const StaticBox box{{0, 1, 0}, {2, 3, 2}};
	SimulationWorld world(3, 0.125f, {}, 1);
	StaticBox bad = box; bad.maximum[0] = bad.minimum[0];
	CHECK(world.addStaticBox(bad) == invalidBodyId, "zero extent rejected");
	bad = box; bad.minimum[2] = std::numeric_limits<float>::quiet_NaN();
	CHECK(world.addStaticBox(bad) == invalidBodyId, "non-finite bounds rejected");
	const BodyId wall = world.addStaticBox(box);
	const BodyId sphere = world.addSphere({{-0.75f, 2, 1}, {2, 0, 0}, 0.5f});
	CHECK(wall == 1 && sphere == 2 && world.bodyCount() == 2 && world.step(), "shared IDs and step");
	SphereBody s{}; CHECK(world.getSphere(sphere, s) && near(s.position[0], -0.5) && near(s.velocity[0], 0), "face touching stops approach");
	StaticBox out{{9, 9, 9}, {10, 10, 10}};
	CHECK(!world.getStaticBox(sphere, out) && out.minimum[0] == 9 && !world.removeSphere(wall), "wrong type rejected unchanged");
	BoxSnapshot snap[1]{}; std::size_t count = 99;
	CHECK(!world.copyStaticBoxes(nullptr, 1, count) && count == 99 && world.copyStaticBoxes(snap, 1, count) && count == 1 && snap[0].id == wall,
		"box snapshots and invalid output");
	CHECK(world.removeStaticBox(wall) && !world.removeStaticBox(wall) && world.bodyCount() == 1 && !world.getStaticBox(wall, out), "stale box lifecycle");
	const BodyId again = world.addStaticBox(box); CHECK(again > sphere && world.bodyCount() == 2, "box ID not reused");
	CHECK(world.addSphere({{10, 2, 0}, {}, 0.5f}) && world.addStaticBox(box) == invalidBodyId, "shared capacity enforced");
	for (int type = 0; type < 3; ++type) {
		SimulationWorld w(2, 0.125f, {}, 1);
		CHECK(w.addStaticBox(box), "contact box");
		const SphereBody initial = type == 0 ? SphereBody{{-0.3f, 0.6f, 1}, {}, 0.5f} :
			(type == 1 ? SphereBody{{-0.3f, 0.6f, -0.0f}, {}, 0.5f} : SphereBody{{-0.2f, 0.8f, -0.2f}, {}, 0.5f});
		const BodyId id = w.addSphere(initial); CHECK(id && w.step() && w.getSphere(id, s), "edge corner step");
		if (type == 0) CHECK(near(s.position[0], -0.3) && near(s.position[1], 0.6), "edge touching unchanged");
		if (type == 1) CHECK(near(s.position[0], -0.3) && near(s.position[1], 0.6), "edge on face boundary unchanged");
		if (type == 2) CHECK(s.position[0] < -0.2f && s.position[1] < 0.8f && s.position[2] < -0.2f, "corner penetration resolved");
	}
	SimulationWorld edge(2, 0.125f, {}, 1);
	CHECK(edge.addStaticBox(box), "edge box");
	const BodyId edgeId = edge.addSphere({{-0.15f, 0.8f, 1}, {}, 0.5f});
	CHECK(edgeId && edge.step() && edge.getSphere(edgeId, s) && near(s.position[0], -0.3) && near(s.position[1], 0.6), "edge normal and penetration");
	SimulationWorld corner(2, 0.125f, {}, 1);
	CHECK(corner.addStaticBox(box), "corner box");
	const BodyId cornerId = corner.addSphere({{-0.125f, 0.875f, -0.125f}, {}, 0.5f});
	CHECK(cornerId && corner.step() && corner.getSphere(cornerId, s) &&
		near(s.position[0], -0.5 / std::sqrt(3.0)) && near(s.position[1], 1.0 - 0.5 / std::sqrt(3.0)) &&
		near(s.position[2], -0.5 / std::sqrt(3.0)), "corner normal and penetration");
	SimulationWorld inside(2, 0.125f, {}, 1);
	CHECK(inside.addStaticBox(box), "inside box");
	const BodyId in = inside.addSphere({{1, 2, 1}, {1, 0, 0}, 0.5f});
	CHECK(in && inside.step() && inside.getSphere(in, s) && near(s.position[0], 2.5) && near(s.velocity[0], 1), "inside exits nearest face preserving outward velocity");
	SimulationWorld tie(2, 0.125f, {}, 1);
	CHECK(tie.addStaticBox(box), "tie box");
	const BodyId tied = tie.addSphere({{1, 2, 1}, {}, 0.5f});
	CHECK(tied && tie.step() && tie.getSphere(tied, s) && near(s.position[0], -0.5), "inside tie chooses minimum X face");
	SimulationWorld separated(2, 0.125f, {}, 1);
	CHECK(separated.addStaticBox(box), "separated box");
	const SphereBody far{{-1, 2, 1}, {}, 0.5f}; const BodyId farId = separated.addSphere(far);
	CHECK(separated.step() && separated.getSphere(farId, s) && same(s, far), "separation unchanged");
	SimulationWorld retreat(2, 0.125f, {}, 1);
	CHECK(retreat.addStaticBox(box), "retreat box");
	const BodyId retreatId = retreat.addSphere({{-0.375f, 2, 1}, {-1, 0, 0}, 0.5f});
	CHECK(retreatId && retreat.step() && retreat.getSphere(retreatId, s) && near(s.position[0], -0.5) && near(s.velocity[0], -1), "touching and separating velocity preserved");
	SimulationWorld floor(2, 0.125f, {0, -8, 0}, 4);
	CHECK(floor.addStaticBox({{-1, 0, -1}, {1, 1, 1}}), "floor box");
	const BodyId falling = floor.addSphere({{0, 1.6f, 0}, {}, 0.5f});
	CHECK(floor.step() && floor.step() && floor.getSphere(falling, s) && near(s.position[1], 1.5) && near(s.velocity[1], 0), "top contact above floor");
	SimulationWorld conflict(2, 0.125f, {}, 1);
	CHECK(conflict.addStaticBox({{-1, 0, -1}, {1, 2, 1}}), "floor conflict box");
	const BodyId trapped = conflict.addSphere({{0, 0.5f, 0}, {}, 0.5f});
	CHECK(trapped && conflict.step() && conflict.getSphere(trapped, s) && near(s.position[1], 0.5), "floor reapplied after box correction");
	SimulationWorld pairFirst(3, 0.125f, {}, 1);
	CHECK(pairFirst.addStaticBox({{0.5f, 1, -1}, {2, 3, 1}}), "pair order box");
	CHECK(pairFirst.addSphere({{-0.5f, 2, 0}, {}, 0.5f, true}), "pair order static sphere");
	const BodyId moving = pairFirst.addSphere({{0.25f, 2, 0}, {}, 0.5f});
	CHECK(moving && pairFirst.step() && pairFirst.getSphere(moving, s) && near(s.position[0], 0), "sphere pair precedes box correction");
	for (bool reverse : {false, true}) {
		SimulationWorld ordered(3, 0.125f, {}, 1);
		const StaticBox left{{-2, 1, -1}, {0, 3, 1}}, right{{0.5f, 1, -1}, {2, 3, 1}};
		CHECK(ordered.addStaticBox(reverse ? right : left) && ordered.addStaticBox(reverse ? left : right), "ordered boxes");
		const BodyId id = ordered.addSphere({{0.25f, 2, 0}, {}, 0.5f});
		CHECK(id && ordered.step() && ordered.getSphere(id, s) && near(s.position[0], reverse ? 0.5 : 0.0), "box insertion order affects conflicting contacts");
	}
	SimulationWorld bounce(2, 0.125f, {}, 1, 0.5f, 1.0f);
	CHECK(bounce.addStaticBox(box), "bounce box");
	const BodyId b = bounce.addSphere({{-0.75f, 2, 1}, {2, 0, 1}, 0.5f});
	CHECK(b && bounce.step() && bounce.getSphere(b, s) && near(s.velocity[0], -1) && near(s.velocity[2], 1), "restitution and tangential velocity");
	SimulationWorld rollback(3, 0.125f, {}, 1);
	const float max = std::numeric_limits<float>::max();
	CHECK(rollback.addStaticBox({{max / 2, max / 2, max / 2}, {max, max, max}}), "extreme box");
	const SphereBody first{{-max, 2, 0}, {0, 1, 0}, 0.5f}, huge{{max, max, max}, {}, max};
	const BodyId firstId = rollback.addSphere(first), hugeId = rollback.addSphere(huge);
	CHECK(firstId && hugeId && !rollback.step() && rollback.stepCount() == 0 && rollback.getSphere(firstId, s) && same(s, first) &&
		rollback.getSphere(hugeId, s) && same(s, huge), "box response overflow rolls back all staged state");
	SimulationWorld guarded(4, 0.125f, {});
	simulation_chunks::Chunk chunk{{SphereBody{{-10, 3, 0}, {}, 0.5f, true}, SphereBody{{-12, 3, 0}, {}, 0.5f, true}}};
	const BodyId player = guarded.addSphere({{0, 3, 0}, {}, 0.25f});
	CHECK(player && simulation_chunks::load(guarded, chunk), "guard setup");
	CHECK(simulation_chunk_step_guard::guardedStep(guarded, chunk, player, -5, 5, 1) == simulation_chunk_step_guard::Result::Stepped &&
		simulation_multi_chunk_guard::guardedStep(guarded, chunk, -5, 5, 1) == simulation_multi_chunk_guard::Result::Stepped, "sphere-only guards step");
	CHECK(guarded.addStaticBox(box) && simulation_chunk_step_guard::guardedStep(guarded, chunk, player, -5, 5, 1) == simulation_chunk_step_guard::Result::Paused &&
		simulation_multi_chunk_guard::guardedStep(guarded, chunk, -5, 5, 1) == simulation_multi_chunk_guard::Result::Paused && guarded.stepCount() == 2,
		"sphere-only guards pause for box");
	std::cout << "Static box checks passed.\n";
	return 0;
}
