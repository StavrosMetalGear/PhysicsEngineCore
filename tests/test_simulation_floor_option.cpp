#include "examples/simulation_replay.h"
#include "experimental/SimulationWorld.h"

#include <array>
#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

// Tests for the opt-in floor setting (FloorConfiguration, Phase 23 Milestone M1). Semantics are
// documented in experimental/README.md and experimental/PHASE17_DESIGN.md.

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr std::array<float, 3> gravity{0.0f, -9.81f, 0.0f};
const FloorConfiguration floorOff{false};

SphereBody falling(float x, float y, float z)
{
	SphereBody body{};
	body.position = {x, y, z};
	body.velocity = {0.0f, 0.0f, 0.0f};
	body.radius = 0.5f;
	return body;
}

bool stepTimes(SimulationWorld& world, unsigned int count)
{
	for (unsigned int i = 0; i < count; ++i) if (!world.step()) return false;
	return true;
}

float speed(const SphereBody& body)
{
	return std::sqrt(body.velocity[0] * body.velocity[0] + body.velocity[1] * body.velocity[1] +
		body.velocity[2] * body.velocity[2]);
}

}

int main()
{
	// Default construction reports the floor enabled; the explicit setting is returned unchanged.
	{
		SimulationWorld world(4, dt, gravity);
		CHECK(world.configuration().floor.enabled, "default floor is enabled");
		WorldConfiguration defaults{};
		CHECK(defaults.floor.enabled, "WorldConfiguration default floor is enabled");
		SimulationWorld off(4, dt, gravity, 1, 0.0f, 0.0f, {}, {}, floorOff);
		CHECK(!off.configuration().floor.enabled, "disabled floor is reported");
		CHECK(!off.configuration().sleep.enabled && !off.configuration().broadphase.enabled,
			"other settings keep their defaults");
	}

	// With the floor disabled a dynamic sphere falls through Y=0; the default floor stops it.
	{
		SimulationWorld off(4, dt, gravity, 1, 0.0f, 0.0f, {}, {}, floorOff);
		SimulationWorld on(4, dt, gravity);
		const BodyId a = off.addSphere(falling(0.0f, 2.0f, 0.0f));
		const BodyId b = on.addSphere(falling(0.0f, 2.0f, 0.0f));
		CHECK(a != invalidBodyId && b != invalidBodyId, "spheres added");
		CHECK(stepTimes(off, 120) && stepTimes(on, 120), "steps succeed");
		SphereBody sa{}, sb{};
		CHECK(off.getSphere(a, sa) && on.getSphere(b, sb), "spheres readable");
		CHECK(sa.position[1] < 0.0f, "floor-disabled sphere falls below Y=0");
		CHECK(sa.velocity[1] < 0.0f, "floor-disabled sphere keeps falling");
		CHECK(std::fabs(sb.position[1] - 0.5f) <= 1e-6f, "default sphere rests on the floor");
		// The floor clamp is also absent from the contact iterations (several iterations, sphere
		// pushed sideways by another sphere near Y=0).
		SimulationWorld iter(4, dt, gravity, 4, 0.0f, 0.0f, {}, {}, floorOff);
		const BodyId c = iter.addSphere(falling(0.0f, 0.2f, 0.0f));
		SphereBody blocker = falling(0.9f, 0.2f, 0.0f);
		blocker.isStatic = true;
		CHECK(c != invalidBodyId && iter.addSphere(blocker) != invalidBodyId, "iteration scene added");
		CHECK(stepTimes(iter, 60), "iteration scene steps");
		SphereBody sc{};
		CHECK(iter.getSphere(c, sc) && sc.position[1] < 0.0f, "no floor clamp in contact iterations");
	}

	// With the floor disabled a sphere resting on a static box stays on it.
	{
		SimulationWorld world(4, dt, gravity, 1, 0.0f, 0.0f, {}, {}, floorOff);
		const BodyId box = world.addStaticBox({{-2.0f, 0.0f, -2.0f}, {2.0f, 1.0f, 2.0f}});
		const BodyId id = world.addSphere(falling(0.25f, 3.0f, -0.5f));
		CHECK(box != invalidBodyId && id != invalidBodyId, "box scene added");
		CHECK(stepTimes(world, 600), "box scene steps");
		SphereBody body{};
		CHECK(world.getSphere(id, body), "sphere readable");
		CHECK(std::fabs(body.position[1] - 1.5f) <= 1e-3f, "sphere rests on the box top");
		CHECK(speed(body) <= 1e-3f, "sphere at rest on the box");
		CHECK(body.position[0] == 0.25f && body.position[2] == -0.5f, "horizontal position unchanged");
	}

	// Segment queries: no floor hit when disabled, the default still reports one.
	{
		SimulationWorld off(4, dt, gravity, 1, 0.0f, 0.0f, {}, {}, floorOff);
		SimulationWorld on(4, dt, gravity);
		const std::array<float, 3> start{0.0f, 2.0f, 0.0f};
		const std::array<float, 3> end{0.0f, -2.0f, 0.0f};
		const std::array<float, 3> below{0.0f, -1.0f, 0.0f};

		FloorSegmentHit floorHit{true, 0.75f};
		CHECK(off.queryFloorSegment(start, end, floorHit) && !floorHit.hit, "disabled floor segment misses");
		CHECK(off.queryFloorSegment(below, end, floorHit) && !floorHit.hit, "disabled floor misses below Y=0");
		CHECK(on.queryFloorSegment(start, end, floorHit) && floorHit.hit && std::fabs(floorHit.fraction - 0.5f) <= 1e-6f,
			"default floor segment hits at half way");
		CHECK(on.queryFloorSegment(below, end, floorHit) && floorHit.hit && floorHit.fraction == 0.0f,
			"default floor hits at start below Y=0");

		SceneSegmentHit scene{SegmentHitKind::Floor, 7, 0.25f};
		CHECK(off.querySceneSegment(start, end, scene) && scene.kind == SegmentHitKind::None, "disabled scene segment misses");
		CHECK(on.querySceneSegment(start, end, scene) && scene.kind == SegmentHitKind::Floor, "default scene segment hits floor");

		FullSceneSegmentHit full{FullSceneSegmentHitKind::Floor, 7, 0.25f};
		CHECK(off.queryFullSceneSegment(start, end, full) && full.kind == FullSceneSegmentHitKind::None,
			"disabled full scene segment misses");
		CHECK(on.queryFullSceneSegment(start, end, full) && full.kind == FullSceneSegmentHitKind::Floor,
			"default full scene segment hits floor");

		// A sphere and a box beyond Y=0 are still reported with the floor disabled.
		SphereBody deep = falling(0.0f, -1.5f, 0.0f);
		deep.isStatic = true;
		const BodyId sphereId = off.addSphere(deep);
		CHECK(sphereId != invalidBodyId, "deep sphere added");
		CHECK(off.querySceneSegment(start, end, scene) && scene.kind == SegmentHitKind::Sphere && scene.id == sphereId,
			"disabled scene segment reports the sphere");
		const BodyId boxId = off.addStaticBox({{-1.0f, -0.5f, -1.0f}, {1.0f, -0.25f, 1.0f}});
		CHECK(boxId != invalidBodyId, "deep box added");
		CHECK(off.queryFullSceneSegment(start, end, full) && full.kind == FullSceneSegmentHitKind::Box && full.id == boxId,
			"disabled full scene segment reports the box");
	}

	// Replay versions 1 and 2 cannot represent the floor setting: floor-disabled logs are rejected
	// by write and replay, and read decodes the floor as enabled.
	{
		using namespace simulation_replay;
		Log log;
		log.configuration = {2, 0.25f, {0.0f, -8.0f, 0.0f}, 1, 0.0f, 0.0f};
		Event add; add.action = Action::Add; add.tick = 0; add.id = 1; add.body = falling(0.0f, 2.0f, 0.0f);
		Event step; step.action = Action::Step; step.tick = 0; step.success = true;
		log.events = {add, step};
		std::string text;
		std::vector<Frame> frames;
		CHECK(write(log, text) && replay(log, frames) && frames.size() == 2, "default log writes");
		Log decoded;
		decoded.configuration.floor.enabled = false;
		CHECK(read(text, decoded) && decoded.configuration.floor.enabled, "read decodes the floor as enabled");
		for (unsigned int version : {1u, 2u}) {
			log.version = version;
			log.configuration.floor.enabled = false;
			std::string rejected = "unchanged";
			std::vector<Frame> rejectedFrames(1);
			CHECK(!write(log, rejected) && rejected == "unchanged", "floor-disabled log is not written");
			CHECK(!replay(log, rejectedFrames) && rejectedFrames.size() == 1, "floor-disabled log is not replayed");
			log.configuration.floor.enabled = true;
		}
	}

	std::cout << "simulation floor option tests passed\n";
	return 0;
}
