#pragma once

// Phase 23 Milestone M4a: rotating-crate scene on the Blender street segment, as host code over the
// experimental SimulationWorld (experimental/SimulationWorld.h). Standard library only: no Windows,
// OpenGL or input code, so tests/test_street_crate.cpp runs exactly the reset, launches and
// stepping that examples/street_demo.cpp --crate runs. Handoff: examples/STREET_DEMO.md.
//
// Scene: a zero-gravity world with the street COL_ boxes (projectiles still hit the road and the
// building), the default Y=0 floor, and one cube crate floating above the road on the side away from
// the building. The center preset fires a projectile from the starting camera straight through the
// crate's center; the off-center preset fires the same shot (same speed, same direction) from a start
// point shifted sideways along the camera's right vector. step() advances the world one fixed step
// and then removes projectiles that left the play area; reset() rebuilds the world.
//
// Host policy only (not physics): the scene layout, launch start point and velocity, the projectile
// bound (oldest removed first), culling of projectiles by horizontal distance, reset, and the
// quaternion-to-matrix conversion used for drawing. The scene adds no gravity, friction, damping or
// contact events. In this batch the crate ignores the floor, the road, the building and other crates
// (experimental/README.md, "Dynamic boxes (M4a, experimental)"); it is never culled and drifts until
// reset.
//
// Limits (stated, not hidden): experimental prototype; repeatability is claimed for the same build
// and machine only, not across compilers or platforms; the stability bound below is guidance checked
// by the test for the preset scenarios, not enforced by the world.

#include "examples/street_asset.h"
#include "examples/street_demo_camera.h"
#include "experimental/SimulationWorld.h"

#include <array>
#include <cstddef>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace street_crate {

using physics::experimental::BodyId;

// ---- Scene constants (every tunable number of the crate scene is here) ----

// World settings. Gravity is exactly zero (the world refuses crates otherwise in M4a); floor
// enabled at its default (it only affects spheres); no sleeping; brute-force contacts.
constexpr float fixedStepSeconds = 1.0f / 60.0f;
constexpr std::array<float, 3> gravity{0.0f, 0.0f, 0.0f};
constexpr unsigned int contactIterations = 4;
// World-wide restitution: the presets close at projectileSpeed, far above bounceThreshold.
constexpr float restitution = 0.5f;
constexpr float bounceThreshold = 1.0f; // m/s

// Crate: a 1 m cube centered 2 m above the road top (COL_Road spans x in [-10, 10], z in [-3, 3],
// top Y = 1). x = 5 is outside the building's x range [-6, 0], so a push along -Z never reaches
// COL_Building (the crate would not collide with it anyway in this batch).
constexpr std::array<float, 3> crateCenter{5.0f, 3.0f, 0.0f};
constexpr float crateHalfExtent = 0.5f;
constexpr float crateMass = 2.0f; // kg; solid-cube inertia I = m (2h)^2 / 6 = 1/3 kg m^2

// Projectiles. Stability guidance (experimental/PHASE17_DESIGN.md, "Units, conventions and stability
// limits"): every body's per-step displacement must stay at or below the smallest radius or half
// extent involved, here projectileRadius = 0.25 m. A projectile moves projectileSpeed * dt =
// 8 / 60 = 0.133 m per step. Closed form for the presets (single frictionless contact on the +Z
// face, e = restitution, m_s = projectileMass, m_c = crateMass, I^-1 = 3 / (kg m^2), offset d):
//   j = (1 + e) v / (1/m_s + 1/m_c + I^-1 d^2)
//   center (d = 0):      j = 1.5 * 8 / 2.5 = 4.8 N s, crate speed j / m_c = 2.4 m/s, no spin;
//   off-center (d = 0.2): j = 12 / 2.62 = 4.58 N s, crate speed 2.29 m/s, spin j d I^-1 = 2.75 rad/s
//   (0.44 turns per second).
// Crate corner displacement per step |v| dt + |w| dt h sqrt(3) = 0.038 + 0.040 = 0.078 m <= 0.25 m.
constexpr float projectileRadius = 0.25f;
constexpr float projectileMass = 0.5f;
constexpr double projectileSpeed = 8.0; // m/s, presets and free launches
constexpr double launchDistance = 1.0; // m ahead of the eye
constexpr double offCenterOffset = 0.2; // m along the starting camera's right vector

// Bounds. At most maxProjectiles projectiles exist at once (oldest removed first); a projectile
// farther than cullDistance horizontally from the origin is removed after a step.
constexpr std::size_t maxProjectiles = 8;
constexpr float cullDistance = 60.0f; // m, horizontal (x, z) distance from the origin

// Starting camera: level with the crate center, on its +Z side, looking along -Z exactly, so the
// center preset travels along the +Z face normal through the crate center and its right vector is +X.
constexpr street_demo::Vec3 startCameraEye{5.0, 3.0, 7.0};
constexpr street_demo::Vec3 startCameraTarget{5.0, 3.0, 0.0};
street_demo::Camera startCamera();

// Column-major 4x4 (OpenGL glMultMatrixd layout) of the rotation of a unit quaternion (w, x, y, z),
// followed by a translation. The quaternion is used as given (no normalization).
street_demo::Matrix4 poseMatrix(const std::array<float, 4>& orientation, const street_demo::Vec3& position);

// Normalized linear interpolation between two unit quaternions (w, x, y, z) at alpha in [0, 1],
// taking the shorter path (b is negated when dot(a, b) < 0). Used for drawing between steps.
std::array<double, 4> nlerp(const std::array<float, 4>& a, const std::array<float, 4>& b, double alpha);

enum class Shot { None, Center, OffCenter, Free };
const char* shotName(Shot shot);

enum class LaunchResult {
	Launched,
	Blocked, // start point overlaps a sphere, a box, the crate or the floor; nothing was added
	Failed, // world refused an operation (capacity or invalid body); treat as an error
};

class CrateScene {
public:
	explicit CrateScene(street_asset::StreetAsset asset);

	// Builds a new world from the constants and the asset: COL_ boxes in node order, then the crate
	// at rest. Clears projectiles and the last shot. Returns false with a message on failure.
	bool reset(std::string& error);

	// Center preset: launch from startCamera() with no offset (labelled Shot::Center).
	LaunchResult fireCenter(BodyId* launched = nullptr);
	// Off-center preset: same shot with the start point moved lateralOffset along the starting
	// camera's right vector (labelled Shot::OffCenter). Pass -offCenterOffset for the mirrored shot.
	LaunchResult fireOffCenter(double lateralOffset = offCenterOffset, BodyId* launched = nullptr);
	// Free launch along the given camera (labelled Shot::Free).
	LaunchResult launch(const street_demo::Camera& camera, BodyId* launched = nullptr);

	// world.step(), then removal of projectiles beyond cullDistance. False if the step or a removal failed.
	bool step();

	bool crate(physics::experimental::DynamicBoxBody& body) const;
	bool projectiles(std::vector<physics::experimental::SphereSnapshot>& out) const; // insertion order

	bool ready() const noexcept { return world_ != nullptr; }
	const physics::experimental::SimulationWorld& world() const { return *world_; }
	const street_asset::StreetAsset& asset() const noexcept { return asset_; }
	BodyId crateId() const noexcept { return crateId_; }
	const std::deque<BodyId>& projectileIds() const noexcept { return projectiles_; } // oldest first
	Shot lastShot() const noexcept { return lastShot_; }
	std::size_t worldCapacity() const noexcept { return asset_.collisionBoxes.size() + 1 + maxProjectiles; }

private:
	LaunchResult launchFrom(const street_demo::Camera& camera, double lateralOffset, Shot label, BodyId* launched);

	street_asset::StreetAsset asset_;
	std::unique_ptr<physics::experimental::SimulationWorld> world_;
	BodyId crateId_ = physics::experimental::invalidBodyId;
	std::deque<BodyId> projectiles_;
	Shot lastShot_ = Shot::None;
};

}
