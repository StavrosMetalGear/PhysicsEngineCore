#pragma once

// Phase 23 Milestone M1b: collision playground scene on the Blender street segment, as host code
// over the experimental SimulationWorld (experimental/SimulationWorld.h). Standard library only: no
// Windows, OpenGL or input code, so tests/test_street_playground.cpp runs exactly the launch,
// reset and stepping that examples/street_demo.cpp --playground runs. Handoff: examples/STREET_DEMO.md.
//
// Scene: a single-layer triangle of colored spheres rests (asleep) on COL_Road; launch() adds a
// projectile ahead of the camera moving along the view direction; step() advances the world one
// fixed step and then removes spheres that left the play area; reset() rebuilds the world.
//
// Host policy only (not physics): spawning, launch velocity and start point, the launch-speed
// range and maximum launch height, the projectile-count bound (oldest removed first), culling by
// horizontal distance, and reset. The playground adds no friction, damping, velocity clamping,
// rotation or contact events; the engine has none of these (see examples/STREET_DEMO.md, Limits).
//
// Limits (stated, not hidden): experimental prototype; repeatability is claimed for the same build
// and machine only, not across compilers or platforms; the stability bound below is guidance for a
// single projectile and is checked by the test for its scenarios, not enforced by the world.

#include "examples/street_asset.h"
#include "examples/street_demo_camera.h"
#include "experimental/SimulationWorld.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace street_playground {

using physics::experimental::BodyId;

// ---- Scene constants (every tunable number of the playground is here) ----

// World settings. Floor enabled (Y=0 plane matches the road slab's bottom), sleeping enabled,
// brute-force contacts (BroadphaseConfiguration{}), as in scripts/ralph/prd.json designDecisions.
constexpr float fixedStepSeconds = 1.0f / 60.0f;
constexpr std::array<float, 3> gravity{0.0f, -9.81f, 0.0f};
constexpr unsigned int contactIterations = 4;
// World-wide restitution: contacts closing faster than bounceThreshold bounce with this factor.
// Resting contact on the road closes at about 9.81/60 = 0.16 m/s per step, far below the
// threshold, so resting spheres do not jitter.
constexpr float restitution = 0.8f;
constexpr float bounceThreshold = 1.0f; // m/s
constexpr float sleepSpeedThreshold = 0.05f; // m/s
constexpr unsigned int sleepRequiredSteps = 30; // 0.5 s at 1/60 s
// reset() pre-steps headlessly until every group sphere sleeps; failure if not reached by then.
constexpr unsigned int maxSettleSteps = 600;

// Spheres. All spheres share one radius, so the stability guidance (experimental/PHASE17_DESIGN.md,
// "Units, conventions and stability limits") bounds every sphere's |v| * dt by 0.5 m, i.e. 30 m/s.
constexpr float sphereRadius = 0.5f;
constexpr float groupMass = 1.0f;
constexpr float projectileMass = 1.0f;

// Group: a single-layer triangle on COL_Road (top Y = 1.0), apex row toward +Z (the starting
// camera), rows extending toward -Z (the building side). Row r (0-based) has r + 1 spheres.
// Neighbours are groupSpacing apart (diameter + groupGap), so no pair starts in contact.
constexpr std::size_t groupRows = 4;
constexpr std::size_t groupSize = groupRows * (groupRows + 1) / 2; // 10
constexpr float groupGap = 0.02f; // m between neighbouring sphere surfaces
constexpr float groupSpacing = 2.0f * sphereRadius + groupGap;
constexpr float groupRestY = 1.0f + sphereRadius; // road top + radius
constexpr float groupApexX = -3.0f; // centered on the building's x range [-6, 0]
constexpr float groupApexZ = 1.5f;
constexpr std::size_t groupColorCount = groupSize; // group sphere i uses color index i
constexpr std::size_t projectileColorIndex = groupColorCount; // one shared projectile color

// Launch policy. The projectile starts launchDistance ahead of the eye along the view direction.
// Speeds are clamped to [launchSpeedMin, launchSpeedMax]. Launches whose start point is above
// maxLaunchHeight are refused, so launch speed plus speed gained from gravity stays at or below
// sqrt(launchSpeedMax^2 + 2 * 9.81 * (maxLaunchHeight - sphereRadius)) = 24.2 m/s (energy bound
// for a single sphere; restitution <= 1 does not add energy), a margin under 30 m/s.
constexpr float launchSpeedDefault = 14.0f; // m/s
constexpr float launchSpeedMin = 6.0f;
constexpr float launchSpeedMax = 20.0f;
constexpr float launchSpeedStep = 2.0f;
constexpr double launchDistance = 1.0; // m ahead of the eye
constexpr double maxLaunchHeight = 10.0; // m, start point Y

// Bounds. At most maxProjectiles launched spheres exist at once (oldest removed first); any
// sphere farther than cullDistance horizontally from the origin is removed after a step.
constexpr std::size_t maxProjectiles = 12;
constexpr float cullDistance = 60.0f; // m, horizontal (x, z) distance from the origin

// Starting camera: on the +Z side of the group, looking along -Z toward the apex sphere so the
// first launch at launchSpeedDefault hits it without moving the camera (built with lookAt).
constexpr street_demo::Vec3 startCameraEye{-3.0, 3.0, 8.0};
constexpr street_demo::Vec3 startCameraTarget{-3.0, 2.0, 1.5};
street_demo::Camera startCamera();

float clampLaunchSpeed(float speed);

// Group rest positions in insertion order (row by row from the apex).
std::array<std::array<float, 3>, groupSize> groupPositions();

enum class Role { Group, Projectile };

struct BodyView {
	BodyId id;
	Role role;
	std::size_t colorIndex; // group: 0..groupColorCount-1; projectile: projectileColorIndex
	bool sleeping;
	physics::experimental::SphereBody body;
};

enum class LaunchResult {
	Launched,
	Blocked, // start point overlaps a sphere, a box or the floor; nothing was added
	TooHigh, // start point above maxLaunchHeight; nothing was added
	Failed, // world refused an operation (capacity or invalid body); treat as an error
};

class Playground {
public:
	explicit Playground(street_asset::StreetAsset asset);

	// Builds a new world from the constants and the asset: COL_ boxes in node order, then the group;
	// pre-steps until every group sphere sleeps. Clears projectiles and the shot count. Returns false
	// with a message on failure (the playground then has no usable world).
	bool reset(std::string& error);

	// Applies the projectile bound (removes the oldest when maxProjectiles exist), then adds a
	// projectile at eye + forwardOf(camera) * launchDistance with velocity
	// forwardOf(camera) * clampLaunchSpeed(speed). The bound is applied before the start check.
	LaunchResult launch(const street_demo::Camera& camera, float speed, BodyId* launched = nullptr);

	// world.step(), then removal of spheres beyond cullDistance. False if the step or a removal failed.
	bool step();

	// Spheres in copySpheres (insertion) order with role, color and sleeping flag.
	bool bodies(std::vector<BodyView>& out) const;

	bool ready() const noexcept { return world_ != nullptr; }
	const physics::experimental::SimulationWorld& world() const { return *world_; }
	const street_asset::StreetAsset& asset() const noexcept { return asset_; }
	const std::vector<BodyId>& boxIds() const noexcept { return boxIds_; } // parallel to asset().collisionBoxes
	const std::vector<BodyId>& groupIds() const noexcept { return groupIds_; } // removed spheres keep their ID here
	const std::deque<BodyId>& projectileIds() const noexcept { return projectiles_; } // oldest first
	std::size_t shotsSinceReset() const noexcept { return shots_; }
	std::size_t worldCapacity() const noexcept { return asset_.collisionBoxes.size() + groupSize + maxProjectiles; }

private:
	struct Record {
		BodyId id;
		Role role;
		std::size_t colorIndex;
	};

	bool removeSphereRecord(BodyId id);

	street_asset::StreetAsset asset_;
	std::unique_ptr<physics::experimental::SimulationWorld> world_;
	std::vector<BodyId> boxIds_;
	std::vector<BodyId> groupIds_;
	std::deque<BodyId> projectiles_;
	std::vector<Record> records_; // live spheres, insertion order
	std::size_t shots_ = 0;
};

}
