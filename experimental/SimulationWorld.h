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

struct WorldConfiguration {
	std::size_t capacity;
	float fixedStepSeconds;
	std::array<float, 3> gravity;
	unsigned int contactIterations;
	float restitution;
	float bounceThreshold;
};

class SimulationWorld {
public:
	SimulationWorld(std::size_t capacity, float fixedStepSeconds, std::array<float, 3> gravity,
		unsigned int contactIterations = 1, float restitution = 0.0f, float bounceThreshold = 0.0f);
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
	bool step();
	WorldConfiguration configuration() const noexcept;
	std::size_t bodyCount() const noexcept;
	std::uint64_t stepCount() const noexcept;

private:
	struct Entry {
		BodyId id;
		SphereBody body;
	};
	struct BoxEntry {
		BodyId id;
		StaticBox box;
	};

	bool advance(const SphereBody& current, SphereBody& next) const;

	std::size_t capacity_;
	float fixedStepSeconds_;
	std::array<float, 3> gravity_;
	unsigned int contactIterations_;
	float restitution_;
	float bounceThreshold_;
	BodyId nextId_ = 1;
	std::uint64_t stepCount_ = 0;
	std::vector<Entry> bodies_;
	std::vector<BoxEntry> boxes_;
	std::vector<SphereBody> staged_;
};

}
