#pragma once

// Milestone M5a: Unreal-independent bridge between the M4a rotating-crate scene
// (examples/street_crate.h) and an Unreal Engine host (unreal/PECrateTest). Plain structs and noexcept
// free functions only; this header includes <cstddef> and <cstdint> and nothing else, so an Unreal
// module can include it without seeing the standard library types, SimulationWorld or street_crate.
// No exception crosses this interface: failures return false (and, where a buffer is given, copy a
// message into it). The bridge has no physics of its own: every state comes from street_crate::CrateScene
// stepped at its fixed step; the bridge only converts units and axes and interpolates between steps.
//
// Frames and units.
//   PhysicsEngineCore (PEC): SI metres and seconds, right-handed, +Y up. In the crate scene the
//     starting camera looks along -Z and its right vector is +X. Orientation is a unit quaternion
//     (w, x, y, z) rotating crate-local into world; angular velocity is in rad/s in the world frame.
//   Unreal Engine (UE): centimetres, left-handed, +Z up, +X forward, +Y right. FVector (X, Y, Z);
//     FQuat stored (X, Y, Z, W).
//   Basis map M (UE = M * PEC), det(M) = -1 (the handedness change):
//         [ 0  0 -1 ]
//     M = [ 1  0  0 ]
//         [ 0  1  0 ]
//   Position (polar vector):     UE = 100 * (-z, x, y) cm; linear velocity likewise in cm/s.
//   Direction (unitless polar):  UE = (-z, x, y).
//   Orientation: R_UE = M R_PEC M^T. For a PEC quaternion (w, x, y, z) this is
//     FQuat(X, Y, Z, W) = (z, -x, -y, w), because an axial vector maps with det(M) * M.
//   Angular velocity (axial):    w_UE = (wz, -wx, -wy) rad/s.
//   No offset or re-centring: the UE origin is the PEC origin.
//
// Crate faces (crate-local axes map with the same M), colors as in street_demo --crate:
//   Face     PEC local normal   UE local normal   color
//   Blue     +Z                 -X                (0.18, 0.38, 0.90)  faces the starting camera
//   Orange   -Z                 +X                (0.95, 0.55, 0.12)
//   Red      +X                 +Y                (0.85, 0.18, 0.18)
//   Cyan     -X                 -Y                (0.15, 0.72, 0.78)
//   Yellow   +Y                 +Z                (0.95, 0.85, 0.15)
//   Purple   -Y                 -Z                (0.45, 0.28, 0.70)
//   White stripe: the band local Y in [0.15, 0.45] * h around the UE local Y axis (PEC: local x in
//   [0.15, 0.45] * h around X), crossing the UE +-X and +-Z faces. Projectiles are magenta
//   (0.95, 0.10, 0.75).
//
// Literal anchors (tests/test_crate_unreal_bridge.cpp checks each one):
//   PEC (1, 0, 0) m -> UE (0, 100, 0) cm; (0, 1, 0) -> (0, 0, 100); (0, 0, 1) -> (-100, 0, 0).
//   Crate start (5, 3, 0) m -> (0, 500, 300) cm. Starting eye (5, 3, 7) m -> (-700, 500, 300) cm,
//   looking along UE +X.
//   PEC 90 deg about +Y (maps +X to -Z) -> UE -90 deg about +Z (maps +Y to +X),
//   FQuat(0, 0, -sin 45 deg, cos 45 deg).
//   Center-shot crate velocity 2.4 m/s along PEC -Z -> 240 cm/s along UE +X.
//   Off-center spin +2.748 rad/s about PEC +Y -> -2.748 rad/s about UE +Z (counter-clockwise in the
//   editor's Top view).
//
// Interpolation: the session keeps the state before and after the last successful step. Commands
// (reset, fire) set both to the state after the command. The interpolated pose at alpha in [0, 1]
// is the converted previous state at alpha 0 and the converted current state at alpha 1 exactly;
// in between, positions and velocities are lerped and the orientation is street_crate::nlerp.
// Limits: experimental host code; repeatable for the same build and machine only.

#include <cstddef>
#include <cstdint>

namespace crate_unreal_bridge {

struct Vector3 {
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;
};

// PEC quaternion, (w, x, y, z) order as in SimulationWorld.
struct PecQuaternion {
	double w = 1.0;
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;
};

// UE quaternion in FQuat member order (X, Y, Z, W).
struct UnrealQuaternion {
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;
	double w = 1.0;
};

// Crate state in PEC units and axes (metres, m/s, rad/s, kg), copied from the world.
struct PecCrateState {
	Vector3 position;
	PecQuaternion orientation;
	Vector3 velocity;
	Vector3 angularVelocity;
	Vector3 halfExtents;
	double mass = 0.0;
};

// Crate pose in UE units and axes.
struct UnrealPose {
	Vector3 locationCm;
	UnrealQuaternion rotation;
	Vector3 velocityCmPerSecond;
	Vector3 angularVelocityRadPerSecond;
};

enum class Face : int { Blue = 0, Orange, Red, Cyan, Yellow, Purple };
constexpr int faceCount = 6;

struct Color {
	float r = 0.0f;
	float g = 0.0f;
	float b = 0.0f;
};

enum class Shot : int { None = 0, Center, OffCenter };

// Scene numbers from examples/street_crate.h, in PEC units.
struct SceneConstants {
	double fixedStepSeconds = 0.0;
	double crateHalfExtentMetres = 0.0;
	double projectileRadiusMetres = 0.0;
	double offCenterOffsetMetres = 0.0; // along the starting camera's right vector (PEC +X)
	std::size_t maxProjectiles = 0;
	Vector3 startEyeMetres;
	Vector3 startTargetMetres;
};

// Summary of the current step state for a debug line.
struct Status {
	std::uint64_t tick = 0; // successful steps since the last reset
	Shot lastShot = Shot::None;
	double crateSpeedMetresPerSecond = 0.0;
	double crateSpinRadiansPerSecond = 0.0;
	std::size_t projectileCount = 0;
};

// ---- Conversions (pure) ----
Vector3 toUnrealLocationCm(const Vector3& pecMetres) noexcept;
Vector3 toUnrealVelocityCmPerSecond(const Vector3& pecMetresPerSecond) noexcept;
Vector3 toUnrealDirection(const Vector3& pecDirection) noexcept;
UnrealQuaternion toUnrealRotation(const PecQuaternion& pec) noexcept;
Vector3 toUnrealAngularVelocity(const Vector3& pecRadiansPerSecond) noexcept;
UnrealPose toUnrealPose(const PecCrateState& pec) noexcept;
Vector3 pecLocalFaceNormal(Face face) noexcept;
Vector3 unrealLocalFaceNormal(Face face) noexcept;
Color faceColor(Face face) noexcept;
Color stripeColor() noexcept;
Color projectileColor() noexcept;
double stripeLow() noexcept; // fraction of the half extent
double stripeHigh() noexcept;
const char* faceName(Face face) noexcept;
const char* shotName(Shot shot) noexcept; // "none", "center", "off-center"
SceneConstants sceneConstants() noexcept;

// ---- Session (opaque, owns one street_crate::CrateScene) ----
struct Session;

// Loads the street GLB at glbPath and resets the scene. On failure session is set to nullptr and a
// message is copied into message (truncated to messageCapacity - 1 characters, always terminated
// when messageCapacity > 0). Every function below returns false for a null or failed session.
bool createSession(const char* glbPath, Session*& session, char* message, std::size_t messageCapacity) noexcept;
void destroySession(Session* session) noexcept;

bool reset(Session* session, char* message, std::size_t messageCapacity) noexcept;
// Presets; false when the launch was blocked or refused (nothing added).
bool fireCenter(Session* session) noexcept;
bool fireOffCenter(Session* session, double lateralOffsetMetres) noexcept;
// One fixed step (street_crate::CrateScene::step); false if it failed.
bool step(Session* session) noexcept;

bool tickCount(const Session* session, std::uint64_t& tick) noexcept;
bool lastShot(const Session* session, Shot& shot) noexcept;
bool status(const Session* session, Status& out) noexcept;
bool crateState(const Session* session, PecCrateState& state) noexcept; // current step state
bool projectileCount(const Session* session, std::size_t& count) noexcept;
// PEC positions of the live projectiles (oldest first); count receives the number written
// (at most capacity); false when capacity is smaller than the number of projectiles.
bool projectilePositions(const Session* session, Vector3* positions, std::size_t capacity, std::size_t& count) noexcept;

// Interpolated UE poses between the previous and current step states, alpha in [0, 1] (clamped;
// NaN is rejected). A projectile without a previous state is shown at its current position.
bool interpolatedCratePose(const Session* session, double alpha, UnrealPose& pose) noexcept;
bool interpolatedProjectileLocationsCm(const Session* session, double alpha, Vector3* locations, std::size_t capacity,
	std::size_t& count) noexcept;

}
