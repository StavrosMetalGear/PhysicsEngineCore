#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace physics::experimental {

using BodyId = std::uint64_t;
constexpr BodyId invalidBodyId = 0;

struct SphereBody {
	std::array<float, 3> position;
	std::array<float, 3> velocity;
	float radius;
	bool isStatic = false;
	float mass = 1.0f;
};

struct SphereSnapshot {
	BodyId id;
	SphereBody body;
};

struct StaticBox {
	std::array<float, 3> minimum;
	std::array<float, 3> maximum;
};

struct BoxSnapshot {
	BodyId id;
	StaticBox box;
};

// Dynamic cube ("crate"), M4a experimental. Orientation is a unit quaternion (w, x, y, z) mapping
// the cube's local frame to the world frame; angular velocity is in the world frame (rad/s).
// Cubes only (all half extents equal) and only in zero-gravity worlds in this batch; see
// experimental/README.md, "Dynamic boxes (M4a, experimental)".
struct DynamicBoxBody {
	std::array<float, 3> position;
	std::array<float, 4> orientation; // unit quaternion w, x, y, z
	std::array<float, 3> velocity;
	std::array<float, 3> angularVelocity; // world frame, rad/s
	std::array<float, 3> halfExtents;
	float mass = 1.0f;
};

struct DynamicBoxSnapshot {
	BodyId id;
	DynamicBoxBody body;
};

struct SphereOverlapPair {
	BodyId first;
	BodyId second;
};

struct SphereSegmentHit {
	BodyId id;
	float fraction;
};

struct BoxSegmentHit {
	BodyId id;
	float fraction;
};

struct FloorSegmentHit {
	bool hit;
	float fraction;
};

enum class FullSceneSegmentHitKind { None, Sphere, Box, Floor };

struct FullSceneSegmentHit {
	FullSceneSegmentHitKind kind;
	BodyId id;
	float fraction;
};

enum class SegmentHitKind { None, Sphere, Floor };

struct SceneSegmentHit {
	SegmentHitKind kind;
	BodyId id;
	float fraction;
};

// Opt-in sleeping, fixed at construction. Disabled by default; while disabled no sleep state is
// tracked and step results are identical to a world without this setting.
struct SleepConfiguration {
	bool enabled = false;
	float linearSpeedThreshold = 0.0f; // m/s, finite and nonnegative
	unsigned int requiredSteps = 1; // consecutive successful steps at or below the threshold, at least 1
};

// Opt-in broadphase candidate filtering, fixed at construction. Disabled by default (brute-force
// nested insertion-order loops). When enabled, a sort-and-sweep filter selects candidates for both
// sphere-sphere and sphere-box contacts; candidates are still resolved in the brute-force order
// (nested insertion order for sphere pairs, box insertion order per sphere) with the same shared
// exact predicates. Step results are intended to equal brute force; this is tested bit for bit
// with this compiler and machine only, not across platforms or compilers.
struct BroadphaseConfiguration {
	bool enabled = false;
};

// Infinite Y=0 floor plane, fixed at construction. Enabled by default (unchanged behaviour).
// When disabled there is no floor clamp in integration or in the contact iterations, and the floor
// and scene segment queries never report a floor hit. Replay v1/v2 reject a floor-disabled world.
struct FloorConfiguration {
	bool enabled = true;
};

struct WorldConfiguration {
	std::size_t capacity;
	float fixedStepSeconds;
	std::array<float, 3> gravity;
	unsigned int contactIterations;
	float restitution;
	float bounceThreshold;
	SleepConfiguration sleep{};
	BroadphaseConfiguration broadphase{};
	FloorConfiguration floor{};
};

class SimulationWorld {
public:
	SimulationWorld(std::size_t capacity, float fixedStepSeconds, std::array<float, 3> gravity,
		unsigned int contactIterations = 1, float restitution = 0.0f, float bounceThreshold = 0.0f,
		SleepConfiguration sleep = {}, BroadphaseConfiguration broadphase = {}, FloorConfiguration floor = {});
	SimulationWorld(const SimulationWorld&) = delete;
	SimulationWorld& operator=(const SimulationWorld&) = delete;
	SimulationWorld(SimulationWorld&&) = delete;
	SimulationWorld& operator=(SimulationWorld&&) = delete;

	BodyId addSphere(const SphereBody& body);
	BodyId addStaticBox(const StaticBox& box);
	bool getStaticBox(BodyId id, StaticBox& box) const;
	bool copyStaticBoxes(BoxSnapshot* results, std::size_t resultCapacity, std::size_t& totalBoxes) const;
	bool removeStaticBox(BodyId id);
	bool getSphere(BodyId id, SphereBody& body) const;
	bool copySpheres(SphereSnapshot* results, std::size_t resultCapacity, std::size_t& totalBodies) const;
	bool querySphere(const std::array<float, 3>& center, float radius,
		BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches,
		BodyId ignoredBody = invalidBodyId) const;
	bool queryAabb(const std::array<float, 3>& minimum, const std::array<float, 3>& maximum,
		BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches,
		BodyId ignoredBody = invalidBodyId) const;
	bool queryBoxesSphere(const std::array<float, 3>& center, float radius,
		BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches,
		BodyId ignoredBody = invalidBodyId) const;
	bool queryBoxesAabb(const std::array<float, 3>& minimum, const std::array<float, 3>& maximum,
		BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches,
		BodyId ignoredBody = invalidBodyId) const;
	bool querySpherePairs(SphereOverlapPair* results, std::size_t resultCapacity, std::size_t& totalMatches) const;
	bool querySegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
		SphereSegmentHit& hit, BodyId ignoredBody = invalidBodyId) const;
	bool queryFloorSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
		FloorSegmentHit& hit) const;
	bool querySceneSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
		SceneSegmentHit& hit, BodyId ignoredBody = invalidBodyId) const;
	bool queryBoxSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
		BoxSegmentHit& hit, BodyId ignoredBody = invalidBodyId) const;
	bool queryFullSceneSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
		FullSceneSegmentHit& hit, BodyId ignoredBody = invalidBodyId) const;
	bool setSphereVelocity(BodyId id, const std::array<float, 3>& velocity);
	bool applySphereImpulse(BodyId id, const std::array<float, 3>& impulse);
	bool applySphereForceForStep(BodyId id, const std::array<float, 3>& force);
	bool setSpherePosition(BodyId id, const std::array<float, 3>& position);
	bool removeSphere(BodyId id);
	bool isSphereSleeping(BodyId id, bool& sleeping) const;
	// Dynamic cubes (M4a). They share capacity and the ID sequence with spheres and static boxes.
	BodyId addDynamicBox(const DynamicBoxBody& body);
	bool getDynamicBox(BodyId id, DynamicBoxBody& body) const;
	bool copyDynamicBoxes(DynamicBoxSnapshot* results, std::size_t resultCapacity, std::size_t& totalBoxes) const;
	bool removeDynamicBox(BodyId id);
	std::size_t dynamicBoxCount() const noexcept;
	bool step();
	WorldConfiguration configuration() const noexcept;
	// Spheres plus static boxes. Dynamic boxes are not counted (use dynamicBoxCount()), but they do
	// use world capacity.
	std::size_t bodyCount() const noexcept;
	std::uint64_t stepCount() const noexcept;

private:
	struct SleepState {
		bool sleeping = false;
		unsigned int quietSteps = 0;
	};
	struct Entry {
		BodyId id;
		SphereBody body;
		SleepState sleep{};
	};
	struct BoxEntry {
		BodyId id;
		StaticBox box;
	};
	struct DynamicBoxEntry {
		BodyId id;
		DynamicBoxBody body;
	};

	// Conservative sphere bounds for the candidate pass: computed in double, widened outward, then
	// rounded outward to float so the shared AABB::intersects test can be used on them.
	struct SweepEntry {
		std::array<float, 3> minimum;
		std::array<float, 3> maximum;
		std::size_t index;
	};
	// Static box bounds (exact float copies) for the sphere-box candidate pass, kept sorted by
	// minimum X (ties by index); `index` is the box's position in insertion-ordered boxes_.
	struct BoxSweepEntry {
		std::array<float, 3> minimum;
		std::array<float, 3> maximum;
		std::size_t index;
	};

	bool advance(const SphereBody& current, SphereBody& next) const;
	bool advanceDynamicBox(const DynamicBoxBody& current, DynamicBoxBody& next) const;
	bool resolvePair(std::size_t first, std::size_t second, bool sleepEnabled);
	bool resolvePairsSweep(bool sleepEnabled);
	void gatherCandidates(std::size_t first, std::size_t after, double displacement, double maxWidth);
	bool resolveBoxesSweep(SphereBody& sphere);
	void gatherBoxCandidates(const SphereBody& sphere, std::size_t from);
	void updateBoxSweepWidth() noexcept;
	static void wake(SleepState& state) noexcept;
	void wakeTouchingSphere(const SphereBody& body) noexcept;
	void wakeTouchingBox(const StaticBox& box) noexcept;
	void wakeSphereAt(std::size_t index) noexcept;
	void propagateWake() noexcept;

	std::size_t capacity_;
	float fixedStepSeconds_;
	std::array<float, 3> gravity_;
	unsigned int contactIterations_;
	float restitution_;
	float bounceThreshold_;
	SleepConfiguration sleep_;
	BroadphaseConfiguration broadphase_;
	FloorConfiguration floor_;
	BodyId nextId_ = 1;
	std::uint64_t stepCount_ = 0;
	std::vector<Entry> bodies_;
	std::vector<BoxEntry> boxes_;
	std::vector<SphereBody> staged_;
	std::vector<SleepState> stagedSleep_;
	std::vector<std::size_t> wakeQueue_;
	std::vector<SweepEntry> sweep_;
	std::vector<std::array<float, 3>> passStart_;
	std::vector<std::size_t> candidates_;
	std::vector<BoxSweepEntry> boxSweep_;
	double boxSweepWidth_ = 0.0;
	std::vector<DynamicBoxEntry> dynamicBoxes_;
	std::vector<DynamicBoxBody> stagedDynamicBoxes_;
};

}
