#include "examples/crate_unreal_bridge.h"

#include "examples/street_asset.h"
#include "examples/street_crate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

// Milestone M5a bridge implementation. Host code only: it forwards to street_crate::CrateScene and
// converts; see examples/crate_unreal_bridge.h for the frames, formulas and limits.

namespace crate_unreal_bridge {

using physics::experimental::DynamicBoxBody;
using physics::experimental::SphereSnapshot;

struct Session {
	std::unique_ptr<street_crate::CrateScene> scene;
	bool ready = false;
	std::uint64_t tick = 0;
	DynamicBoxBody previousCrate{};
	DynamicBoxBody currentCrate{};
	std::vector<SphereSnapshot> previousProjectiles;
	std::vector<SphereSnapshot> currentProjectiles;
};

namespace {

void copyMessage(const char* text, char* message, std::size_t capacity) noexcept
{
	if (message == nullptr || capacity == 0) return;
	const std::size_t length = (std::min)(std::strlen(text), capacity - 1);
	std::memcpy(message, text, length);
	message[length] = '\0';
}

Vector3 toVector(const std::array<float, 3>& v) noexcept { return {v[0], v[1], v[2]}; }

Vector3 lerp(const Vector3& a, const Vector3& b, double alpha) noexcept
{
	// (1 - alpha) a + alpha b: exactly a at alpha 0 and exactly b at alpha 1.
	return {(1.0 - alpha) * a.x + alpha * b.x, (1.0 - alpha) * a.y + alpha * b.y, (1.0 - alpha) * a.z + alpha * b.z};
}

PecCrateState toState(const DynamicBoxBody& body) noexcept
{
	PecCrateState state;
	state.position = toVector(body.position);
	state.orientation = {body.orientation[0], body.orientation[1], body.orientation[2], body.orientation[3]};
	state.velocity = toVector(body.velocity);
	state.angularVelocity = toVector(body.angularVelocity);
	state.halfExtents = toVector(body.halfExtents);
	state.mass = body.mass;
	return state;
}

double length(const Vector3& v) noexcept { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// Copies the scene's crate and projectiles into the session's current state.
bool capture(Session& session)
{
	if (!session.scene->crate(session.currentCrate)) return false;
	return session.scene->projectiles(session.currentProjectiles);
}

bool usable(const Session* session) noexcept { return session != nullptr && session->ready && session->scene != nullptr; }

bool validAlpha(double& alpha) noexcept
{
	if (std::isnan(alpha)) return false;
	alpha = (std::min)(1.0, (std::max)(0.0, alpha));
	return true;
}

bool resetScene(Session& session, std::string& error)
{
	session.ready = false;
	session.tick = 0;
	if (!session.scene->reset(error)) return false;
	if (!capture(session)) {
		error = "crate_unreal_bridge: cannot read the crate scene after reset";
		return false;
	}
	session.previousCrate = session.currentCrate;
	session.previousProjectiles = session.currentProjectiles;
	session.ready = true;
	return true;
}

// After a command: both interpolation ends are the post-command state.
bool afterCommand(Session& session)
{
	if (!capture(session)) {
		session.ready = false;
		return false;
	}
	session.previousCrate = session.currentCrate;
	session.previousProjectiles = session.currentProjectiles;
	return true;
}

} // namespace

// ---- Conversions ----

Vector3 toUnrealDirection(const Vector3& p) noexcept { return {-p.z, p.x, p.y}; }

Vector3 toUnrealLocationCm(const Vector3& p) noexcept { return {-100.0 * p.z, 100.0 * p.x, 100.0 * p.y}; }

Vector3 toUnrealVelocityCmPerSecond(const Vector3& p) noexcept { return toUnrealLocationCm(p); }

UnrealQuaternion toUnrealRotation(const PecQuaternion& q) noexcept { return {q.z, -q.x, -q.y, q.w}; }

Vector3 toUnrealAngularVelocity(const Vector3& w) noexcept { return {w.z, -w.x, -w.y}; }

UnrealPose toUnrealPose(const PecCrateState& pec) noexcept
{
	UnrealPose pose;
	pose.locationCm = toUnrealLocationCm(pec.position);
	pose.rotation = toUnrealRotation(pec.orientation);
	pose.velocityCmPerSecond = toUnrealVelocityCmPerSecond(pec.velocity);
	pose.angularVelocityRadPerSecond = toUnrealAngularVelocity(pec.angularVelocity);
	return pose;
}

Vector3 pecLocalFaceNormal(Face face) noexcept
{
	switch (face) {
	case Face::Blue: return {0.0, 0.0, 1.0};
	case Face::Orange: return {0.0, 0.0, -1.0};
	case Face::Red: return {1.0, 0.0, 0.0};
	case Face::Cyan: return {-1.0, 0.0, 0.0};
	case Face::Yellow: return {0.0, 1.0, 0.0};
	case Face::Purple: return {0.0, -1.0, 0.0};
	}
	return {};
}

Vector3 unrealLocalFaceNormal(Face face) noexcept { return toUnrealDirection(pecLocalFaceNormal(face)); }

Color faceColor(Face face) noexcept
{
	// Same values as the crate colors in examples/street_demo.cpp (--crate).
	switch (face) {
	case Face::Blue: return {0.18f, 0.38f, 0.90f};
	case Face::Orange: return {0.95f, 0.55f, 0.12f};
	case Face::Red: return {0.85f, 0.18f, 0.18f};
	case Face::Cyan: return {0.15f, 0.72f, 0.78f};
	case Face::Yellow: return {0.95f, 0.85f, 0.15f};
	case Face::Purple: return {0.45f, 0.28f, 0.70f};
	}
	return {};
}

Color stripeColor() noexcept { return {0.97f, 0.97f, 0.97f}; }
Color projectileColor() noexcept { return {0.95f, 0.10f, 0.75f}; }
double stripeLow() noexcept { return 0.15; }
double stripeHigh() noexcept { return 0.45; }

const char* faceName(Face face) noexcept
{
	switch (face) {
	case Face::Blue: return "blue";
	case Face::Orange: return "orange";
	case Face::Red: return "red";
	case Face::Cyan: return "cyan";
	case Face::Yellow: return "yellow";
	case Face::Purple: return "purple";
	}
	return "unknown";
}

const char* shotName(Shot shot) noexcept
{
	switch (shot) {
	case Shot::Center: return "center";
	case Shot::OffCenter: return "off-center";
	case Shot::None: break;
	}
	return "none";
}

SceneConstants sceneConstants() noexcept
{
	SceneConstants c;
	c.fixedStepSeconds = street_crate::fixedStepSeconds;
	c.crateHalfExtentMetres = street_crate::crateHalfExtent;
	c.projectileRadiusMetres = street_crate::projectileRadius;
	c.offCenterOffsetMetres = street_crate::offCenterOffset;
	c.maxProjectiles = street_crate::maxProjectiles;
	c.startEyeMetres = {street_crate::startCameraEye[0], street_crate::startCameraEye[1], street_crate::startCameraEye[2]};
	c.startTargetMetres = {street_crate::startCameraTarget[0], street_crate::startCameraTarget[1], street_crate::startCameraTarget[2]};
	return c;
}

// ---- Session ----

bool createSession(const char* glbPath, Session*& session, char* message, std::size_t messageCapacity) noexcept
{
	session = nullptr;
	if (glbPath == nullptr) {
		copyMessage("crate_unreal_bridge: no GLB path given", message, messageCapacity);
		return false;
	}
	try {
		street_asset::StreetAsset asset;
		std::string error;
		if (!street_asset::loadStreetAssetFile(glbPath, asset, error)) {
			const std::string text = "crate_unreal_bridge: cannot load street asset '" + std::string(glbPath) + "': " + error;
			copyMessage(text.c_str(), message, messageCapacity);
			return false;
		}
		auto created = std::make_unique<Session>();
		created->scene = std::make_unique<street_crate::CrateScene>(std::move(asset));
		if (!resetScene(*created, error)) {
			const std::string text = "crate_unreal_bridge: crate scene reset failed: " + error;
			copyMessage(text.c_str(), message, messageCapacity);
			return false;
		}
		session = created.release();
		copyMessage("", message, messageCapacity);
		return true;
	} catch (const std::exception& exception) {
		copyMessage(exception.what(), message, messageCapacity);
	} catch (...) {
		copyMessage("crate_unreal_bridge: unknown exception", message, messageCapacity);
	}
	return false;
}

void destroySession(Session* session) noexcept { delete session; }

bool reset(Session* session, char* message, std::size_t messageCapacity) noexcept
{
	if (session == nullptr || session->scene == nullptr) {
		copyMessage("crate_unreal_bridge: no session", message, messageCapacity);
		return false;
	}
	try {
		std::string error;
		if (!resetScene(*session, error)) {
			copyMessage(error.c_str(), message, messageCapacity);
			return false;
		}
		copyMessage("", message, messageCapacity);
		return true;
	} catch (const std::exception& exception) {
		session->ready = false;
		copyMessage(exception.what(), message, messageCapacity);
	} catch (...) {
		session->ready = false;
		copyMessage("crate_unreal_bridge: unknown exception", message, messageCapacity);
	}
	return false;
}

bool fireCenter(Session* session) noexcept
{
	if (!usable(session)) return false;
	try {
		if (session->scene->fireCenter() != street_crate::LaunchResult::Launched) return false;
		return afterCommand(*session);
	} catch (...) {
		session->ready = false;
	}
	return false;
}

bool fireOffCenter(Session* session, double lateralOffsetMetres) noexcept
{
	if (!usable(session) || !std::isfinite(lateralOffsetMetres)) return false;
	try {
		if (session->scene->fireOffCenter(lateralOffsetMetres) != street_crate::LaunchResult::Launched) return false;
		return afterCommand(*session);
	} catch (...) {
		session->ready = false;
	}
	return false;
}

bool step(Session* session) noexcept
{
	if (!usable(session)) return false;
	try {
		if (!session->scene->step()) return false;
		std::swap(session->previousCrate, session->currentCrate);
		std::swap(session->previousProjectiles, session->currentProjectiles);
		if (!capture(*session)) {
			session->ready = false;
			return false;
		}
		++session->tick;
		return true;
	} catch (...) {
		session->ready = false;
	}
	return false;
}

bool tickCount(const Session* session, std::uint64_t& tick) noexcept
{
	if (!usable(session)) return false;
	tick = session->tick;
	return true;
}

bool lastShot(const Session* session, Shot& shot) noexcept
{
	if (!usable(session)) return false;
	switch (session->scene->lastShot()) {
	case street_crate::Shot::Center: shot = Shot::Center; break;
	case street_crate::Shot::OffCenter: shot = Shot::OffCenter; break;
	default: shot = Shot::None; break; // the bridge never fires free launches
	}
	return true;
}

bool status(const Session* session, Status& out) noexcept
{
	if (!usable(session)) return false;
	Status result;
	result.tick = session->tick;
	if (!lastShot(session, result.lastShot)) return false;
	result.crateSpeedMetresPerSecond = length(toVector(session->currentCrate.velocity));
	result.crateSpinRadiansPerSecond = length(toVector(session->currentCrate.angularVelocity));
	result.projectileCount = session->currentProjectiles.size();
	out = result;
	return true;
}

bool crateState(const Session* session, PecCrateState& state) noexcept
{
	if (!usable(session)) return false;
	state = toState(session->currentCrate);
	return true;
}

bool projectileCount(const Session* session, std::size_t& count) noexcept
{
	if (!usable(session)) return false;
	count = session->currentProjectiles.size();
	return true;
}

bool projectilePositions(const Session* session, Vector3* positions, std::size_t capacity, std::size_t& count) noexcept
{
	if (!usable(session)) return false;
	const std::size_t total = session->currentProjectiles.size();
	if (total > 0 && positions == nullptr) return false;
	count = (std::min)(total, capacity);
	for (std::size_t i = 0; i < count; ++i) positions[i] = toVector(session->currentProjectiles[i].body.position);
	return total <= capacity;
}

bool interpolatedCratePose(const Session* session, double alpha, UnrealPose& pose) noexcept
{
	if (!usable(session) || !validAlpha(alpha)) return false;
	const PecCrateState previous = toState(session->previousCrate);
	const PecCrateState current = toState(session->currentCrate);
	if (alpha == 0.0) {
		pose = toUnrealPose(previous);
		return true;
	}
	if (alpha == 1.0) {
		pose = toUnrealPose(current);
		return true;
	}
	PecCrateState blended = current;
	blended.position = lerp(previous.position, current.position, alpha);
	blended.velocity = lerp(previous.velocity, current.velocity, alpha);
	blended.angularVelocity = lerp(previous.angularVelocity, current.angularVelocity, alpha);
	const std::array<double, 4> q =
		street_crate::nlerp(session->previousCrate.orientation, session->currentCrate.orientation, alpha);
	blended.orientation = {q[0], q[1], q[2], q[3]};
	pose = toUnrealPose(blended);
	return true;
}

bool interpolatedProjectileLocationsCm(const Session* session, double alpha, Vector3* locations, std::size_t capacity,
	std::size_t& count) noexcept
{
	if (!usable(session) || !validAlpha(alpha)) return false;
	const std::size_t total = session->currentProjectiles.size();
	if (total > 0 && locations == nullptr) return false;
	count = (std::min)(total, capacity);
	for (std::size_t i = 0; i < count; ++i) {
		const SphereSnapshot& current = session->currentProjectiles[i];
		Vector3 position = toVector(current.body.position);
		for (const SphereSnapshot& previous : session->previousProjectiles) {
			if (previous.id == current.id) {
				position = lerp(toVector(previous.body.position), position, alpha);
				break;
			}
		}
		locations[i] = toUnrealLocationCm(position);
	}
	return total <= capacity;
}

}
