#include "experimental/SimulationWorld.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

// Item 160 (approved scope, 2026-12-04): a caller iterates one caller-owned result buffer (a
// copySpheres snapshot, a queryAabb result or a querySpherePairs result) and removes several
// dynamic spheres inside that same loop, between steps. Survivors must keep their IDs, state and
// relative order, IDs are never reused, and in non-sleeping configurations the world must then
// step bit for bit like a world that never held the removed bodies.

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL [" << label << "]: " << message << '\n'; return false; } } while (false)

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr float radius = 0.4f;
constexpr std::size_t capacity = 64;
constexpr unsigned int removalStep = 90;
constexpr unsigned int afterSteps = 60;

enum class Fixture { Snapshot, QueryAabb, Pairs };

struct Setup {
	Fixture fixture;
	bool broadphase;
	bool sleep;
};

std::uint32_t bits(float value)
{
	std::uint32_t out = 0;
	std::memcpy(&out, &value, sizeof out);
	return out;
}

bool sameBits(const std::array<float, 3>& a, const std::array<float, 3>& b)
{
	for (std::size_t axis = 0; axis < 3; ++axis) if (bits(a[axis]) != bits(b[axis])) return false;
	return true;
}

bool sameBody(const SphereBody& a, const SphereBody& b)
{
	return sameBits(a.position, b.position) && sameBits(a.velocity, b.velocity) && bits(a.radius) == bits(b.radius) &&
		a.isStatic == b.isStatic && bits(a.mass) == bits(b.mass);
}

bool sameBox(const StaticBox& a, const StaticBox& b)
{
	return sameBits(a.minimum, b.minimum) && sameBits(a.maximum, b.maximum);
}

std::unique_ptr<SimulationWorld> makeWorld(const Setup& setup)
{
	const SleepConfiguration sleep = setup.sleep ? SleepConfiguration{true, 0.3f, 10} : SleepConfiguration{};
	return std::make_unique<SimulationWorld>(capacity, dt, std::array<float, 3>{0.0f, -9.81f, 0.0f}, 4, 0.2f, 0.5f,
		sleep, BroadphaseConfiguration{setup.broadphase});
}

const std::array<StaticBox, 5>& sceneBoxes()
{
	static const std::array<StaticBox, 5> boxes{{
		{{-3.0f, 0.0f, -3.0f}, {3.0f, 1.0f, 3.0f}}, // platform
		{{-3.5f, 1.0f, -3.5f}, {-3.0f, 3.0f, 3.5f}}, // walls around the platform
		{{3.0f, 1.0f, -3.5f}, {3.5f, 3.0f, 3.5f}},
		{{-3.0f, 1.0f, -3.5f}, {3.0f, 3.0f, -3.0f}},
		{{-3.0f, 1.0f, 3.0f}, {3.0f, 3.0f, 3.5f}},
	}};
	return boxes;
}

// Boxes first, then two static spheres and a pile of dynamic spheres; the three highest spheres
// are still falling when the removals happen.
bool buildScene(SimulationWorld& world, BodyId& maxIssued)
{
	maxIssued = invalidBodyId;
	for (const StaticBox& box : sceneBoxes()) {
		const BodyId id = world.addStaticBox(box);
		if (id == invalidBodyId) return false;
		maxIssued = std::max(maxIssued, id);
	}
	std::vector<SphereBody> spheres;
	spheres.push_back({{2.4f, 1.0f + radius, 2.4f}, {}, radius, true});
	spheres.push_back({{-2.4f, 1.0f + radius, -2.4f}, {}, radius, true});
	// Resting dynamic spheres touching the static spheres and each other; they fall asleep early
	// when sleeping is enabled.
	spheres.push_back({{1.6f, 1.0f + radius, 2.4f}, {}, radius});
	spheres.push_back({{-1.6f, 1.0f + radius, -2.4f}, {}, radius});
	spheres.push_back({{0.8f, 1.0f + radius, 2.4f}, {}, radius});
	spheres.push_back({{-0.8f, 1.0f + radius, -2.4f}, {}, radius});
	for (int layer = 0; layer < 4; ++layer) {
		for (int row = 0; row < 3; ++row) {
			for (int column = 0; column < 3; ++column) {
				const int index = (layer * 3 + row) * 3 + column;
				const float jitter = 0.01f * static_cast<float>((index * 7) % 5);
				spheres.push_back({{-0.85f + 0.85f * column + jitter, 1.0f + radius + 1.5f * layer,
					-0.85f + 0.85f * row - jitter}, {}, radius});
			}
		}
	}
	for (int index = 0; index < 3; ++index)
		spheres.push_back({{-0.5f + 0.5f * index, 40.0f + 2.0f * index, 0.3f}, {}, radius});
	// A row of touching spheres resting on the floor outside the pen. The pile above slides without
	// friction and never settles, so these are the bodies that fall asleep when sleeping is enabled.
	for (int index = 0; index < 6; ++index)
		spheres.push_back({{5.0f + 2.0f * radius * index, radius, 0.0f}, {}, radius});
	for (const SphereBody& sphere : spheres) {
		const BodyId id = world.addSphere(sphere);
		if (id == invalidBodyId) return false;
		maxIssued = std::max(maxIssued, id);
	}
	return true;
}

bool snapshot(const SimulationWorld& world, std::vector<SphereSnapshot>& out)
{
	std::size_t total = 0;
	if (!world.copySpheres(nullptr, 0, total)) return false;
	out.assign(total, SphereSnapshot{});
	std::size_t again = 0;
	return world.copySpheres(out.data(), out.size(), again) && again == total;
}

bool boxes(const SimulationWorld& world, std::vector<BoxSnapshot>& out)
{
	std::size_t total = 0;
	if (!world.copyStaticBoxes(nullptr, 0, total)) return false;
	out.assign(total, BoxSnapshot{});
	std::size_t again = 0;
	return world.copyStaticBoxes(out.data(), out.size(), again) && again == total;
}

const SphereSnapshot* find(const std::vector<SphereSnapshot>& list, BodyId id)
{
	for (const SphereSnapshot& entry : list) if (entry.id == id) return &entry;
	return nullptr;
}

bool contains(const std::vector<BodyId>& list, BodyId id)
{
	return std::find(list.begin(), list.end(), id) != list.end();
}

std::string describe(const Setup& setup)
{
	const char* names[] = {"copySpheres", "queryAabb", "querySpherePairs"};
	return std::string(names[static_cast<int>(setup.fixture)]) + (setup.broadphase ? "/broadphase" : "/brute") +
		(setup.sleep ? "/sleeping" : "/awake");
}

struct Totals {
	std::size_t runs = 0;
	std::size_t removed = 0;
	std::size_t removedSleeping = 0;
	std::size_t comparedSteps = 0;
};

bool run(const Setup& setup, Totals& totals)
{
	const std::string label = describe(setup);
	std::unique_ptr<SimulationWorld> world = makeWorld(setup);
	BodyId maxIssued = invalidBodyId;
	CHECK(buildScene(*world, maxIssued), "scene built");
	for (unsigned int index = 0; index < removalStep; ++index) CHECK(world->step(), "setup step");
	CHECK(world->stepCount() >= 30, "at least 30 successful steps before removal");

	// State just before the removals: bodies in contact (sphere-sphere and sphere-box) and moving.
	std::vector<SphereSnapshot> before;
	CHECK(snapshot(*world, before), "snapshot before removal");
	std::vector<bool> sleepingBefore;
	std::size_t moving = 0, sleepingCount = 0, boxContacts = 0;
	for (const SphereSnapshot& entry : before) {
		bool sleeping = false;
		CHECK(world->isSphereSleeping(entry.id, sleeping), "sleep state readable");
		sleepingBefore.push_back(sleeping);
		if (sleeping) ++sleepingCount;
		if (!entry.body.isStatic && (entry.body.velocity[0] != 0.0f || entry.body.velocity[1] != 0.0f ||
			entry.body.velocity[2] != 0.0f)) ++moving;
		std::size_t touching = 0;
		CHECK(world->queryBoxesSphere(entry.body.position, entry.body.radius, nullptr, 0, touching), "box contact query");
		if (touching != 0) ++boxContacts;
	}
	std::size_t pairCount = 0;
	CHECK(world->querySpherePairs(nullptr, 0, pairCount), "pair count query");
	CHECK(pairCount > 0, "spheres in contact before removal");
	CHECK(boxContacts > 0, "spheres in contact with static boxes before removal");
	CHECK(moving > 0, "dynamic spheres moving before removal");
	if (setup.sleep) CHECK(sleepingCount > 0, "sleeping spheres present at removal");
	else CHECK(sleepingCount == 0, "no sleeping spheres without sleep configuration");
	const std::size_t countBefore = world->bodyCount();
	const std::uint64_t ticksBefore = world->stepCount();

	auto isDynamic = [&](BodyId id) {
		const SphereSnapshot* entry = find(before, id);
		return entry != nullptr && !entry->body.isStatic;
	};

	// Iterate one caller-owned result and remove inside the same loop.
	std::vector<BodyId> removed;
	bool inLoopOk = true;
	bool repeatOk = true;
	std::size_t repeated = 0;
	if (setup.fixture == Fixture::Snapshot) {
		std::vector<SphereSnapshot> result;
		CHECK(snapshot(*world, result), "iterated snapshot");
		std::size_t dynamicIndex = 0;
		for (const SphereSnapshot& entry : result) {
			if (entry.body.isStatic) continue;
			if (dynamicIndex++ % 2 == 0) {
				inLoopOk = world->removeSphere(entry.id) && inLoopOk;
				removed.push_back(entry.id);
			}
		}
	} else if (setup.fixture == Fixture::QueryAabb) {
		std::vector<BodyId> result(capacity);
		std::size_t total = 0;
		CHECK(world->queryAabb({-2.0f, 0.0f, -2.0f}, {10.0f, 4.0f, 2.0f}, result.data(), result.size(), total) &&
			total <= result.size(), "iterated AABB query");
		result.resize(total);
		std::size_t dynamicIndex = 0;
		for (BodyId id : result) {
			if (!isDynamic(id)) continue;
			if (dynamicIndex++ % 2 == 1) {
				inLoopOk = world->removeSphere(id) && inLoopOk;
				removed.push_back(id);
			}
		}
	} else {
		std::vector<SphereOverlapPair> result(pairCount);
		std::size_t total = 0;
		CHECK(world->querySpherePairs(result.data(), result.size(), total) && total == pairCount, "iterated pair query");
		std::size_t pairIndex = 0;
		for (const SphereOverlapPair& pair : result) {
			const bool even = pairIndex++ % 2 == 0;
			if (contains(removed, pair.second)) {
				repeatOk = !world->removeSphere(pair.second) && repeatOk; // already removed in this loop
				++repeated;
				continue;
			}
			if (even && isDynamic(pair.second)) {
				inLoopOk = world->removeSphere(pair.second) && inLoopOk;
				removed.push_back(pair.second);
			}
		}
	}
	CHECK(inLoopOk, "every removal inside the loop returned true");
	CHECK(repeatOk, "removing an already removed pair member inside the loop returned false");
	if (setup.fixture == Fixture::Pairs) CHECK(repeated > 0, "pair result revisits a removed sphere inside the loop");
	CHECK(removed.size() >= 2, "at least two spheres removed");
	std::size_t removedSleeping = 0;
	for (BodyId id : removed) {
		CHECK(isDynamic(id), "only dynamic spheres removed");
		for (std::size_t index = 0; index < before.size(); ++index)
			if (before[index].id == id && sleepingBefore[index]) ++removedSleeping;
	}
	if (setup.sleep) CHECK(removedSleeping > 0, "at least one sleeping sphere removed");
	for (BodyId id : removed) CHECK(!world->removeSphere(id), "second removal of the same ID returns false");

	// Removed bodies are gone from every API.
	CHECK(world->bodyCount() == countBefore - removed.size(), "bodyCount drops by exactly the number removed");
	for (BodyId id : removed) {
		SphereBody body{};
		bool sleeping = false;
		CHECK(!world->getSphere(id, body), "getSphere rejects removed ID");
		CHECK(!world->isSphereSleeping(id, sleeping), "isSphereSleeping rejects removed ID");
		CHECK(!world->setSphereVelocity(id, {0.0f, 1.0f, 0.0f}), "setSphereVelocity rejects removed ID");
		CHECK(!world->applySphereImpulse(id, {0.0f, 1.0f, 0.0f}), "applySphereImpulse rejects removed ID");
		CHECK(!world->applySphereForceForStep(id, {0.0f, 1.0f, 0.0f}), "applySphereForceForStep rejects removed ID");
		CHECK(!world->setSpherePosition(id, {0.0f, 5.0f, 0.0f}), "setSpherePosition rejects removed ID");
	}
	CHECK(world->bodyCount() == countBefore - removed.size(), "failed commands leave bodyCount unchanged");

	// Survivors: same IDs, bitwise-unchanged state, original relative order.
	std::vector<SphereSnapshot> after;
	CHECK(snapshot(*world, after), "fresh snapshot after removal");
	std::vector<SphereSnapshot> expected;
	for (const SphereSnapshot& entry : before) if (!contains(removed, entry.id)) expected.push_back(entry);
	CHECK(after.size() == expected.size(), "fresh snapshot holds exactly the survivors");
	for (std::size_t index = 0; index < after.size(); ++index) {
		CHECK(!contains(removed, after[index].id), "fresh snapshot contains no removed ID");
		CHECK(after[index].id == expected[index].id, "survivors keep their original relative order");
		CHECK(sameBody(after[index].body, expected[index].body), "removal does not move survivors (bitwise)");
		SphereBody body{};
		CHECK(world->getSphere(after[index].id, body) && sameBody(body, expected[index].body), "survivor resolves");
	}

	// Reference world: same configuration and boxes, only the survivors, in their original order.
	std::unique_ptr<SimulationWorld> reference;
	std::vector<BodyId> referenceIds;
	if (!setup.sleep) {
		reference = makeWorld(setup);
		for (const StaticBox& box : sceneBoxes()) CHECK(reference->addStaticBox(box) != invalidBodyId, "reference box");
		for (const SphereSnapshot& entry : after) {
			const BodyId id = reference->addSphere(entry.body);
			CHECK(id != invalidBodyId, "reference survivor added");
			referenceIds.push_back(id);
		}
	}

	// Commands on survivor IDs succeed (applied identically to the reference world).
	for (std::size_t index = 0; index < after.size(); ++index) {
		const SphereSnapshot& entry = after[index];
		const std::array<float, 3> zero{0.0f, 0.0f, 0.0f};
		CHECK(world->setSpherePosition(entry.id, entry.body.position), "setSpherePosition on survivor");
		if (reference) CHECK(reference->setSpherePosition(referenceIds[index], entry.body.position), "reference position");
		if (entry.body.isStatic) continue;
		CHECK(world->setSphereVelocity(entry.id, entry.body.velocity), "setSphereVelocity on survivor");
		CHECK(world->applySphereImpulse(entry.id, zero), "applySphereImpulse on survivor");
		CHECK(world->applySphereForceForStep(entry.id, zero), "applySphereForceForStep on survivor");
		if (reference) {
			CHECK(reference->setSphereVelocity(referenceIds[index], entry.body.velocity) &&
				reference->applySphereImpulse(referenceIds[index], zero) &&
				reference->applySphereForceForStep(referenceIds[index], zero), "reference commands");
		}
	}

	// Next step and 60 further steps; compare with the reference after every step.
	for (unsigned int index = 0; index <= afterSteps; ++index) {
		const std::uint64_t ticks = world->stepCount();
		CHECK(world->step(), "step after removal");
		CHECK(world->stepCount() == ticks + 1, "stepCount increases by exactly 1");
		std::vector<SphereSnapshot> current;
		CHECK(snapshot(*world, current) && current.size() == after.size(), "survivor count stable");
		for (std::size_t body = 0; body < current.size(); ++body) {
			SphereBody state{};
			CHECK(current[body].id == after[body].id && world->getSphere(after[body].id, state),
				"survivor still valid after step " << (index + 1));
		}
		if (!reference) continue;
		CHECK(reference->step(), "reference step");
		std::vector<SphereSnapshot> mirrored;
		CHECK(snapshot(*reference, mirrored) && mirrored.size() == current.size(), "reference survivor count");
		for (std::size_t body = 0; body < current.size(); ++body) {
			CHECK(mirrored[body].id == referenceIds[body], "reference order");
			CHECK(sameBody(current[body].body, mirrored[body].body),
				"survivor " << body << " differs from reference after step " << (index + 1));
		}
		std::vector<BoxSnapshot> worldBoxes, referenceBoxes;
		CHECK(boxes(*world, worldBoxes) && boxes(*reference, referenceBoxes) &&
			worldBoxes.size() == referenceBoxes.size(), "box sets readable");
		for (std::size_t box = 0; box < worldBoxes.size(); ++box)
			CHECK(sameBox(worldBoxes[box].box, referenceBoxes[box].box), "box set equal after step " << (index + 1));
		++totals.comparedSteps;
	}
	CHECK(world->stepCount() == ticksBefore + afterSteps + 1, "total ticks after removal");

	// No ID reuse: a new sphere gets an ID above every ID ever issued in this world.
	const BodyId fresh = world->addSphere({{10.0f, 5.0f, 10.0f}, {}, radius});
	CHECK(fresh != invalidBodyId && fresh > maxIssued, "new ID greater than every issued ID");
	for (BodyId id : removed) CHECK(fresh != id, "removed ID not reused");

	++totals.runs;
	totals.removed += removed.size();
	totals.removedSleeping += removedSleeping;
	std::cout << label << ": removed " << removed.size() << " (" << removedSleeping << " sleeping) of " << before.size()
		<< " spheres; " << pairCount << " sphere pairs, " << boxContacts << " spheres touching boxes, " << moving
		<< " moving, " << sleepingCount << " sleeping at removal; " << repeated << " in-loop repeat removals rejected\n";
	return true;
}

}

int main()
{
	Totals totals;
	for (Fixture fixture : {Fixture::Snapshot, Fixture::QueryAabb, Fixture::Pairs}) {
		for (bool broadphase : {false, true}) {
			for (bool sleep : {false, true}) {
				if (!run({fixture, broadphase, sleep}, totals)) return 1;
			}
		}
	}
	std::cout << "removal during iteration: " << totals.runs << " runs, " << totals.removed << " removed ("
		<< totals.removedSleeping << " sleeping), " << totals.comparedSteps << " reference-compared steps\n";
	return 0;
}
