#include "SimulationWorld.h"
#include "physics/Sphere.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace physics::experimental {
namespace {

bool finiteVector(const std::array<float, 3>& values)
{
	for (float value : values) {
		if (!std::isfinite(value)) return false;
	}
	return true;
}

bool validBody(const SphereBody& body)
{
	return finiteVector(body.position) && finiteVector(body.velocity) &&
		std::isfinite(body.radius) && body.radius > 0.0f &&
		std::isfinite(body.mass) && body.mass > 0.0f &&
		(!body.isStatic || (body.velocity[0] == 0.0f && body.velocity[1] == 0.0f && body.velocity[2] == 0.0f));
}

bool storeFloat(double value, float& result)
{
	const double limit = std::numeric_limits<float>::max();
	if (!std::isfinite(value) || value < -limit || value > limit) return false;
	result = static_cast<float>(value);
	return true;
}

// Relative contact margin for wake checks: resting contacts are separated by float rounding,
// so a sleeping sphere counts as touching within 1% of its radius.
constexpr double wakeMarginFraction = 0.01;

// Shared include/physics shapes for the overlap decisions in step(). World bodies are validated
// finite with positive radii and boxes have min < max, so the helpers always take their double
// path, which evaluates the same squared terms, axis order, radius sum and <= comparison as the
// former inline tests (see PHASE17_DESIGN.md, "Collision paths and shared primitives").
Sphere sphereShape(const SphereBody& body)
{
	return {body.position, body.radius};
}

AABB boxShape(const StaticBox& box)
{
	return {box.minimum, box.maximum};
}

bool spheresOverlap(const SphereBody& first, const SphereBody& second)
{
	return sphereShape(first).intersects(sphereShape(second));
}

// Outward rounding of a double bound to float, so a float box built from double bounds contains
// them. Values beyond the float range become the corresponding infinity (or the largest float).
float roundDownToFloat(double value)
{
	const double limit = std::numeric_limits<float>::max();
	if (value < -limit) return -std::numeric_limits<float>::infinity();
	if (value > limit) return std::numeric_limits<float>::max();
	float result = static_cast<float>(value);
	if (static_cast<double>(result) > value) result = std::nextafter(result, -std::numeric_limits<float>::infinity());
	return result;
}

float roundUpToFloat(double value)
{
	const double limit = std::numeric_limits<float>::max();
	if (value > limit) return std::numeric_limits<float>::infinity();
	if (value < -limit) return -std::numeric_limits<float>::max();
	float result = static_cast<float>(value);
	if (static_cast<double>(result) < value) result = std::nextafter(result, std::numeric_limits<float>::infinity());
	return result;
}

bool sphereTouchesSleeper(const SphereBody& other, const SphereBody& sleeper)
{
	double distanceSquared = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double offset = static_cast<double>(other.position[axis]) - sleeper.position[axis];
		distanceSquared += offset * offset;
	}
	const double reach = static_cast<double>(other.radius) + sleeper.radius * (1.0 + wakeMarginFraction);
	return distanceSquared <= reach * reach;
}

bool boxTouchesSleeper(const StaticBox& box, const SphereBody& sleeper)
{
	double distanceSquared = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double center = sleeper.position[axis];
		const double closest = (std::max)(static_cast<double>(box.minimum[axis]),
			(std::min)(center, static_cast<double>(box.maximum[axis])));
		distanceSquared += (center - closest) * (center - closest);
	}
	const double reach = sleeper.radius * (1.0 + wakeMarginFraction);
	return distanceSquared <= reach * reach;
}

bool resolveContact(SphereBody& first, SphereBody& second, float restitution, float bounceThreshold)
{
	if (first.isStatic && second.isStatic) return true;
	// Overlap decision: shared Sphere predicate. Normal, depth and response remain world code.
	if (!spheresOverlap(first, second)) return true;
	std::array<double, 3> normal{};
	double distanceSquared = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		normal[axis] = static_cast<double>(second.position[axis]) - first.position[axis];
		distanceSquared += normal[axis] * normal[axis];
	}
	const double radiusSum = static_cast<double>(first.radius) + second.radius;
	const double distance = std::sqrt(distanceSquared);
	if (distance == 0.0) {
		normal = {1.0, 0.0, 0.0};
	} else {
		for (double& component : normal) component /= distance;
	}
	const double massSum = static_cast<double>(first.mass) + second.mass;
	const double firstWeight = first.isStatic ? 0.0 : (second.isStatic ? 1.0 : second.mass / massSum);
	const double secondWeight = second.isStatic ? 0.0 : (first.isStatic ? 1.0 : first.mass / massSum);
	const double penetration = radiusSum - distance;
	double relativeSpeed = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		relativeSpeed += (static_cast<double>(second.velocity[axis]) - first.velocity[axis]) * normal[axis];
	}
	const double bounce = -relativeSpeed >= bounceThreshold ? restitution : 0.0;
	const double impulse = relativeSpeed < 0.0 ? -(1.0 + bounce) * relativeSpeed : 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		if (!storeFloat(static_cast<double>(first.position[axis]) - penetration * firstWeight * normal[axis], first.position[axis]) ||
			!storeFloat(static_cast<double>(second.position[axis]) + penetration * secondWeight * normal[axis], second.position[axis]) ||
			!storeFloat(static_cast<double>(first.velocity[axis]) - impulse * firstWeight * normal[axis], first.velocity[axis]) ||
			!storeFloat(static_cast<double>(second.velocity[axis]) + impulse * secondWeight * normal[axis], second.velocity[axis])) return false;
	}
	return true;
}

// Outward widening for candidate bounds. Bounds are computed in double from float positions and
// radii; the exact predicate in resolveContact also works in double, so its rounding is many
// orders of magnitude below this relative margin. Widening only adds candidates, which the exact
// predicate then rejects, so it cannot change results.
double boundsPad(double center, double radius)
{
	return (std::fabs(center) + radius) * (1.0 / 1048576.0);
}

bool resolveBox(SphereBody& sphere, const StaticBox& box, float restitution, float bounceThreshold)
{
	if (sphere.isStatic) return true;
	// Overlap decision: shared AABB-sphere predicate. Normal, depth and response remain world code.
	if (!intersects_aabb_sphere(boxShape(box), sphereShape(sphere))) return true;
	std::array<double, 3> normal{};
	double distanceSquared = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double center = sphere.position[axis];
		const double closest = (std::max)(static_cast<double>(box.minimum[axis]),
			(std::min)(center, static_cast<double>(box.maximum[axis])));
		normal[axis] = center - closest;
		distanceSquared += normal[axis] * normal[axis];
	}
	const double radius = sphere.radius;
	double penetration;
	if (distanceSquared > 0.0) {
		const double distance = std::sqrt(distanceSquared);
		for (double& value : normal) value /= distance;
		penetration = radius - distance;
	} else {
		double nearest = std::numeric_limits<double>::infinity();
		std::size_t selected = 0;
		double sign = -1.0;
		for (std::size_t axis = 0; axis < 3; ++axis) {
			const double lower = static_cast<double>(sphere.position[axis]) - box.minimum[axis];
			const double upper = static_cast<double>(box.maximum[axis]) - sphere.position[axis];
			if (lower < nearest) { nearest = lower; selected = axis; sign = -1.0; }
			if (upper < nearest) { nearest = upper; selected = axis; sign = 1.0; }
		}
		normal = {}; normal[selected] = sign; penetration = nearest + radius;
	}
	double speed = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) speed += sphere.velocity[axis] * normal[axis];
	const double bounce = -speed >= bounceThreshold ? restitution : 0.0;
	const double correction = speed < 0.0 ? -(1.0 + bounce) * speed : 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		if (!storeFloat(static_cast<double>(sphere.position[axis]) + penetration * normal[axis], sphere.position[axis]) ||
			!storeFloat(static_cast<double>(sphere.velocity[axis]) + correction * normal[axis], sphere.velocity[axis])) return false;
	}
	return true;
}

}

SimulationWorld::SimulationWorld(std::size_t capacity, float fixedStepSeconds, std::array<float, 3> gravity,
	unsigned int contactIterations, float restitution, float bounceThreshold, SleepConfiguration sleep,
	BroadphaseConfiguration broadphase, FloorConfiguration floor)
	: capacity_(capacity), fixedStepSeconds_(fixedStepSeconds), gravity_(gravity), contactIterations_(contactIterations),
	  restitution_(restitution), bounceThreshold_(bounceThreshold), sleep_(sleep), broadphase_(broadphase), floor_(floor)
{
	if (!std::isfinite(sleep_.linearSpeedThreshold) || sleep_.linearSpeedThreshold < 0.0f || sleep_.requiredSteps == 0) {
		throw std::invalid_argument("Invalid sleep speed threshold or required step count");
	}
	if (!std::isfinite(fixedStepSeconds_) || fixedStepSeconds_ <= 0.0f || !finiteVector(gravity_) ||
		contactIterations_ == 0 || contactIterations_ > 32 || !std::isfinite(restitution_) ||
		restitution_ < 0.0f || restitution_ > 1.0f || !std::isfinite(bounceThreshold_) || bounceThreshold_ < 0.0f) {
		throw std::invalid_argument("Invalid simulation timestep, gravity, contact iterations, restitution, or bounce threshold");
	}
	bodies_.reserve(capacity_);
	boxes_.reserve(capacity_);
	staged_.reserve(capacity_);
	if (sleep_.enabled) {
		stagedSleep_.reserve(capacity_);
		wakeQueue_.reserve(capacity_);
	}
	if (broadphase_.enabled) {
		sweep_.reserve(capacity_);
		passStart_.reserve(capacity_);
		candidates_.reserve(capacity_);
		boxSweep_.reserve(capacity_);
	}
}

void SimulationWorld::wake(SleepState& state) noexcept
{
	state.sleeping = false;
	state.quietSteps = 0;
}

void SimulationWorld::wakeTouchingSphere(const SphereBody& body) noexcept
{
	for (std::size_t index = 0; index < bodies_.size(); ++index) {
		Entry& entry = bodies_[index];
		if (entry.sleep.sleeping && sphereTouchesSleeper(body, entry.body)) {
			wake(entry.sleep);
			wakeQueue_.push_back(index);
		}
	}
	propagateWake();
}

void SimulationWorld::wakeTouchingBox(const StaticBox& box) noexcept
{
	for (std::size_t index = 0; index < bodies_.size(); ++index) {
		Entry& entry = bodies_[index];
		if (entry.sleep.sleeping && boxTouchesSleeper(box, entry.body)) {
			wake(entry.sleep);
			wakeQueue_.push_back(index);
		}
	}
	propagateWake();
}

void SimulationWorld::wakeSphereAt(std::size_t index) noexcept
{
	wake(bodies_[index].sleep);
	wakeTouchingSphere(bodies_[index].body);
}

// Breadth-first wake of sleeping spheres that touch a sphere woken by a command or structural
// change. Each sphere enters the queue at most once (only on a sleeping-to-awake transition), so
// the queue reserved at construction never grows beyond capacity.
void SimulationWorld::propagateWake() noexcept
{
	for (std::size_t cursor = 0; cursor < wakeQueue_.size(); ++cursor) {
		const SphereBody& source = bodies_[wakeQueue_[cursor]].body;
		for (std::size_t index = 0; index < bodies_.size(); ++index) {
			Entry& entry = bodies_[index];
			if (entry.sleep.sleeping && sphereTouchesSleeper(source, entry.body)) {
				wake(entry.sleep);
				wakeQueue_.push_back(index);
			}
		}
	}
	wakeQueue_.clear();
}

bool SimulationWorld::isSphereSleeping(BodyId id, bool& sleeping) const
{
	for (const Entry& entry : bodies_) {
		if (entry.id == id) {
			sleeping = entry.sleep.sleeping;
			return true;
		}
	}
	return false;
}

BodyId SimulationWorld::addSphere(const SphereBody& body)
{
	if (!validBody(body) || bodies_.size() + boxes_.size() >= capacity_ || nextId_ == invalidBodyId) return invalidBodyId;
	const BodyId id = nextId_;
	if (sleep_.enabled) wakeTouchingSphere(body);
	bodies_.push_back({id, body, {}});
	nextId_ = id == std::numeric_limits<BodyId>::max() ? invalidBodyId : id + 1;
	return id;
}

BodyId SimulationWorld::addStaticBox(const StaticBox& box)
{
	if (!finiteVector(box.minimum) || !finiteVector(box.maximum) || bodies_.size() + boxes_.size() >= capacity_ || nextId_ == invalidBodyId)
		return invalidBodyId;
	for (std::size_t axis = 0; axis < 3; ++axis) if (box.minimum[axis] >= box.maximum[axis]) return invalidBodyId;
	const BodyId id = nextId_;
	if (sleep_.enabled) wakeTouchingBox(box);
	boxes_.push_back({id, box});
	if (broadphase_.enabled) {
		// Sorted insert within storage reserved at construction (box count never exceeds capacity).
		const BoxSweepEntry entry{box.minimum, box.maximum, boxes_.size() - 1};
		auto position = std::upper_bound(boxSweep_.begin(), boxSweep_.end(), entry,
			[](const BoxSweepEntry& a, const BoxSweepEntry& b) {
				return a.minimum[0] < b.minimum[0] || (a.minimum[0] == b.minimum[0] && a.index < b.index);
			});
		boxSweep_.insert(position, entry);
		updateBoxSweepWidth();
	}
	nextId_ = id == std::numeric_limits<BodyId>::max() ? invalidBodyId : id + 1;
	return id;
}

// Largest X extent of any static box, padded outward like boundsPad, so the sorted search in
// gatherBoxCandidates can start at the first entry whose maximum X might reach the query.
void SimulationWorld::updateBoxSweepWidth() noexcept
{
	double width = 0.0;
	for (const BoxSweepEntry& entry : boxSweep_)
		width = (std::max)(width, static_cast<double>(entry.maximum[0]) - entry.minimum[0]);
	boxSweepWidth_ = width + boundsPad(width, 0.0);
}

bool SimulationWorld::getStaticBox(BodyId id, StaticBox& box) const
{
	for (const BoxEntry& entry : boxes_) if (entry.id == id) { box = entry.box; return true; }
	return false;
}

bool SimulationWorld::copyStaticBoxes(BoxSnapshot* results, std::size_t resultCapacity, std::size_t& totalBoxes) const
{
	if (resultCapacity != 0 && results == nullptr) return false;
	std::size_t count = 0;
	for (const BoxEntry& entry : boxes_) {
		if (count == resultCapacity) break;
		results[count++] = {entry.id, entry.box};
	}
	totalBoxes = boxes_.size();
	return true;
}

bool SimulationWorld::removeStaticBox(BodyId id)
{
	for (auto entry = boxes_.begin(); entry != boxes_.end(); ++entry) {
		if (entry->id == id) {
			const StaticBox removed = entry->box;
			const std::size_t removedIndex = static_cast<std::size_t>(entry - boxes_.begin());
			boxes_.erase(entry);
			if (broadphase_.enabled) {
				// Drop the entry and shift later insertion indices; sort order is unaffected.
				boxSweep_.erase(std::remove_if(boxSweep_.begin(), boxSweep_.end(),
					[removedIndex](const BoxSweepEntry& value) { return value.index == removedIndex; }), boxSweep_.end());
				for (BoxSweepEntry& value : boxSweep_) if (value.index > removedIndex) --value.index;
				updateBoxSweepWidth();
			}
			if (sleep_.enabled) wakeTouchingBox(removed);
			return true;
		}
	}
	return false;
}

bool SimulationWorld::getSphere(BodyId id, SphereBody& body) const
{
	for (const Entry& entry : bodies_) {
		if (entry.id == id) {
			body = entry.body;
			return true;
		}
	}
	return false;
}

bool SimulationWorld::copySpheres(SphereSnapshot* results, std::size_t resultCapacity, std::size_t& totalBodies) const
{
	if (resultCapacity != 0 && results == nullptr) return false;
	std::size_t count = 0;
	for (const Entry& entry : bodies_) {
		if (count == resultCapacity) break;
		results[count++] = {entry.id, entry.body};
	}
	totalBodies = bodies_.size();
	return true;
}

bool SimulationWorld::querySphere(const std::array<float, 3>& center, float radius,
	BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches, BodyId ignoredBody) const
{
	if (!finiteVector(center) || !std::isfinite(radius) || radius < 0.0f ||
		(resultCapacity != 0 && results == nullptr)) return false;

	std::size_t count = 0;
	const Sphere query{center, radius};
	for (const Entry& entry : bodies_) {
		if (entry.id == ignoredBody) continue;
		const Sphere sphere{entry.body.position, entry.body.radius};
		if (query.intersects(sphere)) {
			if (count < resultCapacity) results[count] = entry.id;
			++count;
		}
	}
	totalMatches = count;
	return true;
}

bool SimulationWorld::queryAabb(const std::array<float, 3>& minimum, const std::array<float, 3>& maximum,
	BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches, BodyId ignoredBody) const
{
	if (!finiteVector(minimum) || !finiteVector(maximum) || (resultCapacity != 0 && results == nullptr)) return false;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		if (minimum[axis] > maximum[axis]) return false;
	}

	std::size_t count = 0;
	const AABB box{minimum, maximum};
	for (const Entry& entry : bodies_) {
		if (entry.id == ignoredBody) continue;
		const Sphere sphere{entry.body.position, entry.body.radius};
		if (intersects_aabb_sphere(box, sphere)) {
			if (count < resultCapacity) results[count] = entry.id;
			++count;
		}
	}
	totalMatches = count;
	return true;
}

bool SimulationWorld::querySpherePairs(SphereOverlapPair* results, std::size_t resultCapacity,
	std::size_t& totalMatches) const
{
	if (resultCapacity != 0 && results == nullptr) return false;
	const std::size_t size = bodies_.size();
	if (size > 1) {
		std::size_t a = size;
		std::size_t b = size - 1;
		if (a % 2 == 0) a /= 2;
		else b /= 2;
		if (a > std::numeric_limits<std::size_t>::max() / b) return false;
	}
	std::size_t count = 0;
	for (std::size_t first = 0; first < size; ++first) {
		const Sphere a{bodies_[first].body.position, bodies_[first].body.radius};
		for (std::size_t second = first + 1; second < size; ++second) {
			const Sphere b{bodies_[second].body.position, bodies_[second].body.radius};
			if (a.intersects(b)) {
				if (count < resultCapacity) results[count] = {bodies_[first].id, bodies_[second].id};
				++count;
			}
		}
	}
	totalMatches = count;
	return true;
}

bool SimulationWorld::queryBoxesSphere(const std::array<float, 3>& center, float radius,
	BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches, BodyId ignoredBody) const
{
	if (!finiteVector(center) || !std::isfinite(radius) || radius < 0.0f ||
		(resultCapacity != 0 && results == nullptr)) return false;
	const Sphere sphere{center, radius};
	std::size_t count = 0;
	for (const BoxEntry& entry : boxes_) {
		if (entry.id != ignoredBody && intersects_aabb_sphere({entry.box.minimum, entry.box.maximum}, sphere)) {
			if (count < resultCapacity) results[count] = entry.id;
			++count;
		}
	}
	totalMatches = count;
	return true;
}

bool SimulationWorld::queryBoxesAabb(const std::array<float, 3>& minimum, const std::array<float, 3>& maximum,
	BodyId* results, std::size_t resultCapacity, std::size_t& totalMatches, BodyId ignoredBody) const
{
	if (!finiteVector(minimum) || !finiteVector(maximum) || (resultCapacity != 0 && results == nullptr)) return false;
	for (std::size_t axis = 0; axis < 3; ++axis) if (minimum[axis] > maximum[axis]) return false;
	const AABB query{minimum, maximum};
	std::size_t count = 0;
	for (const BoxEntry& entry : boxes_) {
		if (entry.id != ignoredBody && query.intersects({entry.box.minimum, entry.box.maximum})) {
			if (count < resultCapacity) results[count] = entry.id;
			++count;
		}
	}
	totalMatches = count;
	return true;
}

bool SimulationWorld::querySegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
	SphereSegmentHit& hit, BodyId ignoredBody) const
{
	if (!finiteVector(start) || !finiteVector(end)) return false;

	std::array<double, 3> direction{};
	double lengthSquared = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		direction[axis] = static_cast<double>(end[axis]) - start[axis];
		lengthSquared += direction[axis] * direction[axis];
	}
	SphereSegmentHit closest{invalidBodyId, 0.0f};
	double closestFraction = 0.0;
	for (const Entry& entry : bodies_) {
		if (entry.id == ignoredBody) continue;
		std::array<double, 3> offset{};
		double distanceSquared = 0.0;
		double projection = 0.0;
		for (std::size_t axis = 0; axis < 3; ++axis) {
			offset[axis] = static_cast<double>(entry.body.position[axis]) - start[axis];
			distanceSquared += offset[axis] * offset[axis];
			projection += offset[axis] * direction[axis];
		}
		const double radius = entry.body.radius;
		const double radiusSquared = radius * radius;
		double fraction = 0.0;
		if (distanceSquared > radiusSquared) {
			if (lengthSquared == 0.0 || projection <= 0.0) continue;
			const double centerFraction = projection / lengthSquared;
			double perpendicularSquared = 0.0;
			for (std::size_t axis = 0; axis < 3; ++axis) {
				const double perpendicular = offset[axis] - centerFraction * direction[axis];
				perpendicularSquared += perpendicular * perpendicular;
			}
			if (perpendicularSquared > radiusSquared) continue;
			fraction = centerFraction - std::sqrt((radiusSquared - perpendicularSquared) / lengthSquared);
			if (fraction < 0.0) fraction = 0.0;
			if (fraction > 1.0) continue;
		}
		if (closest.id == invalidBodyId || fraction < closestFraction) {
			closest = {entry.id, static_cast<float>(fraction)};
			closestFraction = fraction;
		}
	}
	hit = closest;
	return true;
}

bool SimulationWorld::queryFloorSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
	FloorSegmentHit& hit) const
{
	if (!finiteVector(start) || !finiteVector(end)) return false;
	FloorSegmentHit result{false, 0.0f};
	if (!floor_.enabled) {
		// No floor plane: never a hit.
	} else if (start[1] <= 0.0f) {
		result.hit = true;
	} else if (end[1] <= 0.0f) {
		result.hit = true;
		result.fraction = static_cast<float>(static_cast<double>(start[1]) /
			(static_cast<double>(start[1]) - end[1]));
	}
	hit = result;
	return true;
}

bool SimulationWorld::queryBoxSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
	BoxSegmentHit& hit, BodyId ignoredBody) const
{
	if (!finiteVector(start) || !finiteVector(end)) return false;
	BoxSegmentHit closest{invalidBodyId, 0.0f};
	double closestFraction = 0.0;
	for (const BoxEntry& entry : boxes_) {
		if (entry.id == ignoredBody) continue;
		double first = 0.0, last = 1.0;
		bool intersects = true;
		for (std::size_t axis = 0; axis < 3; ++axis) {
			const double direction = static_cast<double>(end[axis]) - start[axis];
			if (direction == 0.0) {
				if (start[axis] < entry.box.minimum[axis] || start[axis] > entry.box.maximum[axis]) { intersects = false; break; }
				continue;
			}
			double a = (static_cast<double>(entry.box.minimum[axis]) - start[axis]) / direction;
			double b = (static_cast<double>(entry.box.maximum[axis]) - start[axis]) / direction;
			if (a > b) std::swap(a, b);
			first = (std::max)(first, a);
			last = (std::min)(last, b);
			if (first > last) { intersects = false; break; }
		}
		if (intersects && (closest.id == invalidBodyId || first < closestFraction)) {
			closest = {entry.id, static_cast<float>(first)};
			closestFraction = first;
		}
	}
	hit = closest;
	return true;
}

bool SimulationWorld::querySceneSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
	SceneSegmentHit& hit, BodyId ignoredBody) const
{
	SphereSegmentHit sphere{};
	FloorSegmentHit floor{};
	if (!querySegment(start, end, sphere, ignoredBody) || !queryFloorSegment(start, end, floor)) return false;
	if (floor.hit && (sphere.id == invalidBodyId || floor.fraction <= sphere.fraction)) {
		hit = {SegmentHitKind::Floor, invalidBodyId, floor.fraction};
	} else if (sphere.id != invalidBodyId) {
		hit = {SegmentHitKind::Sphere, sphere.id, sphere.fraction};
	} else {
		hit = {SegmentHitKind::None, invalidBodyId, 0.0f};
	}
	return true;
}

bool SimulationWorld::queryFullSceneSegment(const std::array<float, 3>& start, const std::array<float, 3>& end,
	FullSceneSegmentHit& hit, BodyId ignoredBody) const
{
	SceneSegmentHit scene{};
	BoxSegmentHit box{};
	if (!querySceneSegment(start, end, scene, ignoredBody) || !queryBoxSegment(start, end, box, ignoredBody)) return false;
	if (box.id != invalidBodyId && (scene.kind == SegmentHitKind::None || box.fraction < scene.fraction)) {
		hit = {FullSceneSegmentHitKind::Box, box.id, box.fraction};
	} else if (scene.kind == SegmentHitKind::Floor) {
		hit = {FullSceneSegmentHitKind::Floor, invalidBodyId, scene.fraction};
	} else if (scene.kind == SegmentHitKind::Sphere) {
		hit = {FullSceneSegmentHitKind::Sphere, scene.id, scene.fraction};
	} else {
		hit = {FullSceneSegmentHitKind::None, invalidBodyId, 0.0f};
	}
	return true;
}

bool SimulationWorld::setSphereVelocity(BodyId id, const std::array<float, 3>& velocity)
{
	if (!finiteVector(velocity)) return false;
	for (Entry& entry : bodies_) {
		if (entry.id == id) {
			if (entry.body.isStatic) return false;
			entry.body.velocity = velocity;
			if (sleep_.enabled) wakeSphereAt(static_cast<std::size_t>(&entry - bodies_.data()));
			return true;
		}
	}
	return false;
}

bool SimulationWorld::applySphereImpulse(BodyId id, const std::array<float, 3>& impulse)
{
	if (!finiteVector(impulse)) return false;
	for (Entry& entry : bodies_) {
		if (entry.id == id) {
			if (entry.body.isStatic) return false;
			std::array<float, 3> velocity{};
			for (std::size_t axis = 0; axis < 3; ++axis) {
				if (!storeFloat(static_cast<double>(entry.body.velocity[axis]) +
					static_cast<double>(impulse[axis]) / entry.body.mass, velocity[axis])) return false;
			}
			entry.body.velocity = velocity;
			if (sleep_.enabled) wakeSphereAt(static_cast<std::size_t>(&entry - bodies_.data()));
			return true;
		}
	}
	return false;
}

bool SimulationWorld::applySphereForceForStep(BodyId id, const std::array<float, 3>& force)
{
	if (!finiteVector(force)) return false;
	for (Entry& entry : bodies_) {
		if (entry.id == id) {
			if (entry.body.isStatic) return false;
			std::array<float, 3> velocity{};
			for (std::size_t axis = 0; axis < 3; ++axis) {
				const double delta = static_cast<double>(force[axis]) * fixedStepSeconds_ / entry.body.mass;
				if (!storeFloat(static_cast<double>(entry.body.velocity[axis]) + delta, velocity[axis])) return false;
			}
			entry.body.velocity = velocity;
			if (sleep_.enabled) wakeSphereAt(static_cast<std::size_t>(&entry - bodies_.data()));
			return true;
		}
	}
	return false;
}

bool SimulationWorld::setSpherePosition(BodyId id, const std::array<float, 3>& position)
{
	if (!finiteVector(position)) return false;
	for (Entry& entry : bodies_) {
		if (entry.id == id) {
			const SphereBody previous = entry.body;
			entry.body.position = position;
			if (sleep_.enabled) {
				if (!entry.body.isStatic) wake(entry.sleep);
				wakeTouchingSphere(previous);
				wakeTouchingSphere(entry.body);
			}
			return true;
		}
	}
	return false;
}

bool SimulationWorld::removeSphere(BodyId id)
{
	for (auto entry = bodies_.begin(); entry != bodies_.end(); ++entry) {
		if (entry->id == id) {
			const SphereBody removed = entry->body;
			bodies_.erase(entry);
			if (sleep_.enabled) wakeTouchingSphere(removed);
			return true;
		}
	}
	return false;
}

bool SimulationWorld::advance(const SphereBody& current, SphereBody& next) const
{
	next = current;
	if (current.isStatic) return true;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		next.velocity[axis] += gravity_[axis] * fixedStepSeconds_;
		next.position[axis] += next.velocity[axis] * fixedStepSeconds_;
	}
	if (!finiteVector(next.position) || !finiteVector(next.velocity)) return false;
	if (floor_.enabled && next.position[1] <= next.radius) {
		next.position[1] = next.radius;
		if (next.velocity[1] < 0.0f)
			next.velocity[1] = -next.velocity[1] >= bounceThreshold_ ? -next.velocity[1] * restitution_ : 0.0f;
	}
	return true;
}

// One sphere pair in the contact pass: sleep handling, then the exact predicate and response in
// resolveContact (a non-overlapping pair is a no-op there).
bool SimulationWorld::resolvePair(std::size_t first, std::size_t second, bool sleepEnabled)
{
	if (sleepEnabled) {
		SleepState& firstSleep = stagedSleep_[first];
		SleepState& secondSleep = stagedSleep_[second];
		if (firstSleep.sleeping || secondSleep.sleeping) {
			if (firstSleep.sleeping && secondSleep.sleeping) return true;
			const SphereBody& awake = firstSleep.sleeping ? staged_[second] : staged_[first];
			if (awake.isStatic || !spheresOverlap(staged_[first], staged_[second])) return true;
			wake(firstSleep.sleeping ? firstSleep : secondSleep);
		}
	}
	return resolveContact(staged_[first], staged_[second], restitution_, bounceThreshold_);
}

// Collects, in ascending index order, every index greater than `after` whose pass-start bounds
// overlap the current bounds of `first` widened by `displacement`, the largest per-axis distance
// any sphere has moved since the pass started. A sphere that moved at most `displacement` and
// overlaps `first` now must therefore be collected.
void SimulationWorld::gatherCandidates(std::size_t first, std::size_t after, double displacement, double maxWidth)
{
	candidates_.clear();
	const SphereBody& body = staged_[first];
	AABB query{};
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double center = body.position[axis];
		const double reach = static_cast<double>(body.radius) + boundsPad(center, body.radius) + displacement;
		query.min[axis] = roundDownToFloat(center - reach);
		query.max[axis] = roundUpToFloat(center + reach);
	}
	// Entries are sorted by minimum x; an entry with maximum x >= low x has minimum x >= low x - maxWidth.
	const double searchLow = static_cast<double>(query.min[0]) - maxWidth;
	auto entry = std::lower_bound(sweep_.begin(), sweep_.end(), searchLow,
		[](const SweepEntry& value, double key) { return value.minimum[0] < key; });
	for (; entry != sweep_.end() && entry->minimum[0] <= query.max[0]; ++entry) {
		if (entry->index <= after) continue;
		// Candidate test: shared AABB::intersects on outward-rounded float bounds.
		if (query.intersects(AABB{entry->minimum, entry->maximum})) candidates_.push_back(entry->index);
	}
	std::sort(candidates_.begin(), candidates_.end());
}

// Collects, in ascending insertion order, every static box with index >= `from` whose bounds
// overlap the sphere's current bounds (computed in double, widened by boundsPad, rounded outward
// to float). A box that the exact predicate in resolveBox reports as touching is always collected.
void SimulationWorld::gatherBoxCandidates(const SphereBody& sphere, std::size_t from)
{
	candidates_.clear();
	AABB query{};
	for (std::size_t axis = 0; axis < 3; ++axis) {
		const double center = sphere.position[axis];
		const double reach = static_cast<double>(sphere.radius) + boundsPad(center, sphere.radius);
		query.min[axis] = roundDownToFloat(center - reach);
		query.max[axis] = roundUpToFloat(center + reach);
	}
	const double low = query.min[0];
	const double searchLow = low - boxSweepWidth_ - boundsPad(low, boxSweepWidth_);
	auto entry = std::lower_bound(boxSweep_.begin(), boxSweep_.end(), searchLow,
		[](const BoxSweepEntry& value, double key) { return value.minimum[0] < key; });
	for (; entry != boxSweep_.end() && entry->minimum[0] <= query.max[0]; ++entry) {
		if (entry->index < from) continue;
		if (query.intersects(AABB{entry->minimum, entry->maximum})) candidates_.push_back(entry->index);
	}
	std::sort(candidates_.begin(), candidates_.end());
}

// Broadphase sphere-box pass for one sphere. Produces the same resolutions, in the same ascending
// box insertion order, as the brute-force loop over every box: the sphere only moves when a box
// resolution moves it, and then the boxes after that one are gathered again from the new position.
// Skipped boxes do not touch the sphere when brute force would reach them, so resolveBox would be
// a no-op for them.
bool SimulationWorld::resolveBoxesSweep(SphereBody& sphere)
{
	if (sphere.isStatic) return true; // resolveBox is a no-op for static spheres
	std::size_t from = 0;
	bool regather = true;
	while (regather) {
		regather = false;
		gatherBoxCandidates(sphere, from);
		for (std::size_t candidate = 0; candidate < candidates_.size(); ++candidate) {
			const std::size_t box = candidates_[candidate];
			const std::array<float, 3> before = sphere.position;
			if (!resolveBox(sphere, boxes_[box].box, restitution_, bounceThreshold_)) return false;
			if (sphere.position != before) {
				from = box + 1;
				regather = true;
				break;
			}
		}
	}
	return true;
}

// Broadphase sphere pair pass. Produces the same pair resolutions, in the same nested insertion
// order, as the brute-force loop: every pair that overlaps when the brute-force loop would reach
// it is a candidate. Pairs skipped here do not overlap at that moment and would be no-ops.
// Corrections move spheres during the pass, so candidates are not frozen at the pass start:
// the row of `first` is re-gathered whenever resolving a pair moves `first`, and every gather is
// widened by the largest displacement seen so far in this pass.
bool SimulationWorld::resolvePairsSweep(bool sleepEnabled)
{
	const std::size_t count = staged_.size();
	sweep_.clear();
	passStart_.clear();
	double maxWidth = 0.0;
	for (std::size_t index = 0; index < count; ++index) {
		const SphereBody& body = staged_[index];
		SweepEntry entry{};
		entry.index = index;
		for (std::size_t axis = 0; axis < 3; ++axis) {
			const double center = body.position[axis];
			const double reach = static_cast<double>(body.radius) + boundsPad(center, body.radius);
			entry.minimum[axis] = roundDownToFloat(center - reach);
			entry.maximum[axis] = roundUpToFloat(center + reach);
		}
		maxWidth = (std::max)(maxWidth, static_cast<double>(entry.maximum[0]) - entry.minimum[0]);
		sweep_.push_back(entry);
		passStart_.push_back(body.position);
	}
	maxWidth += boundsPad(maxWidth, 0.0);
	std::sort(sweep_.begin(), sweep_.end(), [](const SweepEntry& a, const SweepEntry& b) {
		return a.minimum[0] < b.minimum[0] || (a.minimum[0] == b.minimum[0] && a.index < b.index);
	});

	double displacement = 0.0;
	const auto moved = [this](std::size_t index) {
		double largest = 0.0;
		for (std::size_t axis = 0; axis < 3; ++axis) {
			const double distance = std::fabs(static_cast<double>(staged_[index].position[axis]) - passStart_[index][axis]);
			largest = (std::max)(largest, distance);
		}
		return largest;
	};
	for (std::size_t first = 0; first < count; ++first) {
		std::size_t after = first;
		bool regather = true;
		while (regather) {
			regather = false;
			gatherCandidates(first, after, displacement, maxWidth);
			for (std::size_t candidate = 0; candidate < candidates_.size(); ++candidate) {
				const std::size_t second = candidates_[candidate];
				const std::array<float, 3> before = staged_[first].position;
				if (!resolvePair(first, second, sleepEnabled)) return false;
				displacement = (std::max)(displacement, (std::max)(moved(first), moved(second)));
				if (staged_[first].position != before) {
					after = second;
					regather = true;
					break;
				}
			}
		}
	}
	return true;
}

bool SimulationWorld::step()
{
	if (stepCount_ == std::numeric_limits<std::uint64_t>::max()) return false;
	const bool sleepEnabled = sleep_.enabled;
	staged_.clear();
	stagedSleep_.clear();
	SphereBody next{};
	for (const Entry& entry : bodies_) {
		if (sleepEnabled && entry.sleep.sleeping) next = entry.body;
		else if (!advance(entry.body, next)) return false;
		staged_.push_back(next);
		if (sleepEnabled) stagedSleep_.push_back(entry.sleep);
	}
	for (unsigned int iteration = 0; iteration < contactIterations_; ++iteration) {
		if (broadphase_.enabled) {
			if (!resolvePairsSweep(sleepEnabled)) return false;
		} else {
			// Reference brute-force loop, kept inline as before; resolvePair mirrors its body.
			for (std::size_t first = 0; first < staged_.size(); ++first) {
				for (std::size_t second = first + 1; second < staged_.size(); ++second) {
					if (sleepEnabled) {
						SleepState& firstSleep = stagedSleep_[first];
						SleepState& secondSleep = stagedSleep_[second];
						if (firstSleep.sleeping || secondSleep.sleeping) {
							if (firstSleep.sleeping && secondSleep.sleeping) continue;
							const SphereBody& awake = firstSleep.sleeping ? staged_[second] : staged_[first];
							if (awake.isStatic || !spheresOverlap(staged_[first], staged_[second])) continue;
							wake(firstSleep.sleeping ? firstSleep : secondSleep);
						}
					}
					if (!resolveContact(staged_[first], staged_[second], restitution_, bounceThreshold_)) return false;
				}
			}
		}
		for (std::size_t index = 0; index < staged_.size(); ++index) {
			if (sleepEnabled && stagedSleep_[index].sleeping) continue;
			if (broadphase_.enabled) {
				if (!resolveBoxesSweep(staged_[index])) return false;
				continue;
			}
			for (const BoxEntry& box : boxes_) if (!resolveBox(staged_[index], box.box, restitution_, bounceThreshold_)) return false;
		}
		for (std::size_t index = 0; index < staged_.size(); ++index) {
			if (sleepEnabled && stagedSleep_[index].sleeping) continue;
			SphereBody& body = staged_[index];
			if (floor_.enabled && !body.isStatic && body.position[1] <= body.radius) {
				body.position[1] = body.radius;
				if (body.velocity[1] < 0.0f)
					body.velocity[1] = -body.velocity[1] >= bounceThreshold_ ? -body.velocity[1] * restitution_ : 0.0f;
			}
		}
	}
	if (sleepEnabled) {
		const double threshold = sleep_.linearSpeedThreshold;
		for (std::size_t index = 0; index < staged_.size(); ++index) {
			SleepState& state = stagedSleep_[index];
			SphereBody& body = staged_[index];
			if (body.isStatic || state.sleeping) continue;
			if (bodies_[index].sleep.sleeping) continue; // woken by contact during this step; quietSteps is already zero
			double speedSquared = 0.0;
			for (float component : body.velocity) speedSquared += static_cast<double>(component) * component;
			if (speedSquared > threshold * threshold) {
				state.quietSteps = 0;
				continue;
			}
			if (state.quietSteps < sleep_.requiredSteps) ++state.quietSteps;
			if (state.quietSteps >= sleep_.requiredSteps) {
				state.sleeping = true;
				body.velocity = {0.0f, 0.0f, 0.0f};
			}
		}
	}
	for (std::size_t index = 0; index < staged_.size(); ++index) {
		bodies_[index].body = staged_[index];
		if (sleepEnabled) bodies_[index].sleep = stagedSleep_[index];
	}
	++stepCount_;
	return true;
}

WorldConfiguration SimulationWorld::configuration() const noexcept
{
	return {capacity_, fixedStepSeconds_, gravity_, contactIterations_, restitution_, bounceThreshold_, sleep_, broadphase_, floor_};
}

std::size_t SimulationWorld::bodyCount() const noexcept
{
	return bodies_.size() + boxes_.size();
}

std::uint64_t SimulationWorld::stepCount() const noexcept
{
	return stepCount_;
}

}
