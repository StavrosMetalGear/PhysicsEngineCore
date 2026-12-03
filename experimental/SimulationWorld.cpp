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

bool resolveContact(SphereBody& first, SphereBody& second, float restitution, float bounceThreshold)
{
	if (first.isStatic && second.isStatic) return true;
	std::array<double, 3> normal{};
	double distanceSquared = 0.0;
	for (std::size_t axis = 0; axis < 3; ++axis) {
		normal[axis] = static_cast<double>(second.position[axis]) - first.position[axis];
		distanceSquared += normal[axis] * normal[axis];
	}
	const double radiusSum = static_cast<double>(first.radius) + second.radius;
	if (distanceSquared > radiusSum * radiusSum) return true;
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

bool resolveBox(SphereBody& sphere, const StaticBox& box, float restitution, float bounceThreshold)
{
	if (sphere.isStatic) return true;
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
	if (distanceSquared > radius * radius) return true;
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
	unsigned int contactIterations, float restitution, float bounceThreshold)
	: capacity_(capacity), fixedStepSeconds_(fixedStepSeconds), gravity_(gravity), contactIterations_(contactIterations),
	  restitution_(restitution), bounceThreshold_(bounceThreshold)
{
	if (!std::isfinite(fixedStepSeconds_) || fixedStepSeconds_ <= 0.0f || !finiteVector(gravity_) ||
		contactIterations_ == 0 || contactIterations_ > 32 || !std::isfinite(restitution_) ||
		restitution_ < 0.0f || restitution_ > 1.0f || !std::isfinite(bounceThreshold_) || bounceThreshold_ < 0.0f) {
		throw std::invalid_argument("Invalid simulation timestep, gravity, contact iterations, restitution, or bounce threshold");
	}
	bodies_.reserve(capacity_);
	boxes_.reserve(capacity_);
	staged_.reserve(capacity_);
}

BodyId SimulationWorld::addSphere(const SphereBody& body)
{
	if (!validBody(body) || bodies_.size() + boxes_.size() >= capacity_ || nextId_ == invalidBodyId) return invalidBodyId;
	const BodyId id = nextId_;
	bodies_.push_back({id, body});
	nextId_ = id == std::numeric_limits<BodyId>::max() ? invalidBodyId : id + 1;
	return id;
}

BodyId SimulationWorld::addStaticBox(const StaticBox& box)
{
	if (!finiteVector(box.minimum) || !finiteVector(box.maximum) || bodies_.size() + boxes_.size() >= capacity_ || nextId_ == invalidBodyId)
		return invalidBodyId;
	for (std::size_t axis = 0; axis < 3; ++axis) if (box.minimum[axis] >= box.maximum[axis]) return invalidBodyId;
	const BodyId id = nextId_;
	boxes_.push_back({id, box});
	nextId_ = id == std::numeric_limits<BodyId>::max() ? invalidBodyId : id + 1;
	return id;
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
		if (entry->id == id) { boxes_.erase(entry); return true; }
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
	if (start[1] <= 0.0f) {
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
			entry.body.position = position;
			return true;
		}
	}
	return false;
}

bool SimulationWorld::removeSphere(BodyId id)
{
	for (auto entry = bodies_.begin(); entry != bodies_.end(); ++entry) {
		if (entry->id == id) {
			bodies_.erase(entry);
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
	if (next.position[1] <= next.radius) {
		next.position[1] = next.radius;
		if (next.velocity[1] < 0.0f)
			next.velocity[1] = -next.velocity[1] >= bounceThreshold_ ? -next.velocity[1] * restitution_ : 0.0f;
	}
	return true;
}

bool SimulationWorld::step()
{
	if (stepCount_ == std::numeric_limits<std::uint64_t>::max()) return false;
	staged_.clear();
	SphereBody next{};
	for (const Entry& entry : bodies_) {
		if (!advance(entry.body, next)) return false;
		staged_.push_back(next);
	}
	for (unsigned int iteration = 0; iteration < contactIterations_; ++iteration) {
		for (std::size_t first = 0; first < staged_.size(); ++first) {
			for (std::size_t second = first + 1; second < staged_.size(); ++second) {
				if (!resolveContact(staged_[first], staged_[second], restitution_, bounceThreshold_)) return false;
			}
		}
		for (SphereBody& body : staged_)
			for (const BoxEntry& box : boxes_) if (!resolveBox(body, box.box, restitution_, bounceThreshold_)) return false;
		for (SphereBody& body : staged_) {
			if (!body.isStatic && body.position[1] <= body.radius) {
				body.position[1] = body.radius;
				if (body.velocity[1] < 0.0f)
					body.velocity[1] = -body.velocity[1] >= bounceThreshold_ ? -body.velocity[1] * restitution_ : 0.0f;
			}
		}
	}
	for (std::size_t index = 0; index < staged_.size(); ++index) {
		bodies_[index].body = staged_[index];
	}
	++stepCount_;
	return true;
}

WorldConfiguration SimulationWorld::configuration() const noexcept
{
	return {capacity_, fixedStepSeconds_, gravity_, contactIterations_, restitution_, bounceThreshold_};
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
