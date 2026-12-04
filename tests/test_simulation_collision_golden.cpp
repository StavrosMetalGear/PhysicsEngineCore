#include "examples/street_asset.h"
#include "experimental/SimulationWorld.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using namespace physics::experimental;

#define CHECK(condition, message) \
	do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

// Phase 17 collision closure (P17C-001): fixed record of default-configuration (broadphase off)
// step results for mixed sphere and box scenes. After every step, every sphere's BodyId,
// position, velocity and sleep state bit patterns are hashed with 64-bit FNV-1a; the final hash
// of each scene is compared with a constant below.
//
// The constants were captured from the unmodified d0fb9f1 world code with MSVC cl 19.51.36260
// x64 Release (build directory out/phase11-c-api) on 2026-12-04. They record that build's
// results only; they are not a cross-platform determinism claim. Never update them to match
// changed world code: a mismatch means default results changed.

#ifndef STREET_SEGMENT_GLB_PATH
#error "STREET_SEGMENT_GLB_PATH must be defined by the build"
#endif

namespace {

constexpr float dt = 1.0f / 60.0f;
constexpr std::array<float, 3> gravity{0.0f, -9.81f, 0.0f};

constexpr std::uint64_t goldenStreet = 0x693B2878BF871454ULL;
constexpr std::uint64_t goldenSeams = 0x80EDEF5D5739B2F7ULL;
constexpr std::uint64_t goldenSeamsReversed = 0x917FF52F962D2627ULL;
constexpr std::uint64_t goldenSleeping = 0x7CB00A99E2EA57DBULL;

// Deterministic 64-bit LCG; standard distributions are implementation-defined.
class Lcg {
public:
	explicit Lcg(std::uint64_t seed) : state_(seed) {}
	float uniform(float low, float high)
	{
		state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
		const float unit = static_cast<float>(state_ >> 40) / static_cast<float>(1ULL << 24);
		return low + (high - low) * unit;
	}

private:
	std::uint64_t state_;
};

class Fnv1a {
public:
	void bytes(const void* data, std::size_t size)
	{
		const unsigned char* p = static_cast<const unsigned char*>(data);
		for (std::size_t i = 0; i < size; ++i) {
			value_ ^= p[i];
			value_ *= 0x100000001B3ULL;
		}
	}
	void u64(std::uint64_t v)
	{
		unsigned char out[8];
		for (int i = 0; i < 8; ++i) out[i] = static_cast<unsigned char>((v >> (8 * i)) & 0xFF);
		bytes(out, 8);
	}
	void floats(const std::array<float, 3>& values)
	{
		for (float f : values) {
			std::uint32_t bits = 0;
			std::memcpy(&bits, &f, sizeof bits);
			u64(bits);
		}
	}
	std::uint64_t value() const { return value_; }

private:
	std::uint64_t value_ = 0xCBF29CE484222325ULL;
};

bool hashSpheres(const SimulationWorld& world, Fnv1a& hash)
{
	std::vector<SphereSnapshot> spheres(world.configuration().capacity);
	std::size_t total = 0;
	if (!world.copySpheres(spheres.data(), spheres.size(), total) || total > spheres.size()) return false;
	hash.u64(total);
	for (std::size_t index = 0; index < total; ++index) {
		const SphereSnapshot& snapshot = spheres[index];
		bool sleeping = false;
		if (!world.isSphereSleeping(snapshot.id, sleeping)) return false;
		hash.u64(snapshot.id);
		hash.floats(snapshot.body.position);
		hash.floats(snapshot.body.velocity);
		hash.u64(sleeping ? 1u : 0u);
	}
	return true;
}

struct Counts {
	std::size_t spheres = 0;
	std::size_t boxes = 0;
	std::size_t sleepingBeforeCommands = 0;
};

// Steps `steps` times, hashing after every step; `commands(world, step)` runs before each step.
template <typename Commands>
bool run(SimulationWorld& world, unsigned int steps, Commands commands, std::uint64_t& result)
{
	Fnv1a hash;
	for (unsigned int step = 0; step < steps; ++step) {
		if (!commands(world, step)) { std::cerr << "command failed before step " << step << '\n'; return false; }
		if (!world.step()) { std::cerr << "step " << step << " failed\n"; return false; }
		if (!hashSpheres(world, hash)) { std::cerr << "hash failed at step " << step << '\n'; return false; }
	}
	result = hash.value();
	return true;
}

bool noCommands(SimulationWorld&, unsigned int) { return true; }

int report(const char* name, std::uint64_t actual, std::uint64_t expected)
{
	std::cout << name << ": 0x" << std::hex << std::uppercase << std::setw(16) << std::setfill('0') << actual <<
		std::dec << (actual == expected ? " (matches)" : " (MISMATCH)") << '\n';
	return actual == expected ? 0 : 1;
}

// Scene (a): the committed street segment, floor disabled, spheres dropped on the road, on the
// building roof, on the edges and beyond them.
bool streetScene(std::uint64_t& result, Counts& counts)
{
	street_asset::StreetAsset asset;
	std::string error;
	if (!street_asset::loadStreetAssetFile(STREET_SEGMENT_GLB_PATH, asset, error)) {
		std::cerr << "street asset: " << error << '\n';
		return false;
	}
	const std::array<SphereBody, 16> drops{{
		{{0.0f, 4.0f, 0.0f}, {}, 0.5f},
		{{0.0f, 6.0f, 0.1f}, {}, 0.5f}, // stacked above the first
		{{5.0f, 3.0f, 1.0f}, {0.5f, 0.0f, -0.25f}, 0.35f, false, 2.0f},
		{{-8.0f, 5.0f, -2.0f}, {}, 0.75f, false, 0.5f},
		{{-3.0f, 11.0f, -8.0f}, {}, 0.5f}, // roof
		{{-1.0f, 10.0f, -6.0f}, {0.25f, 0.0f, 0.0f}, 0.4f}, // roof, rolling off the +x edge
		{{-5.75f, 12.0f, -10.5f}, {}, 0.6f}, // roof corner
		{{10.2f, 4.0f, 0.0f}, {}, 0.5f}, // road +x edge
		{{0.0f, 4.0f, 3.1f}, {}, 0.5f}, // road +z edge
		{{-10.25f, 5.0f, -2.9f}, {}, 0.45f}, // road corner
		{{12.0f, 4.0f, 0.0f}, {}, 0.5f}, // beyond +x
		{{0.0f, 4.0f, 5.0f}, {0.0f, 0.0f, -1.0f}, 0.5f}, // beyond +z, moving toward the road side
		{{-6.1f, 10.0f, -8.0f}, {}, 0.3f}, // building -x side
		{{0.2f, 12.0f, -4.8f}, {}, 0.5f}, // building corner over the road
		{{3.0f, 2.0f, 0.0f}, {-2.0f, 0.0f, 0.0f}, 0.25f, false, 0.25f},
		{{-2.0f, 3.0f, -4.5f}, {0.0f, 0.0f, 1.0f}, 0.5f}, // between building and road
	}};
	SimulationWorld world(asset.collisionBoxes.size() + drops.size(), dt, gravity, 4, 0.3f, 1.0f, {}, {},
		FloorConfiguration{false});
	for (const street_asset::CollisionBox& box : asset.collisionBoxes) {
		if (world.addStaticBox(box.box) == invalidBodyId) return false;
	}
	for (const SphereBody& body : drops) {
		if (world.addSphere(body) == invalidBodyId) return false;
	}
	counts = {drops.size(), asset.collisionBoxes.size()};
	return run(world, 240, noCommands, result);
}

// Scene (b) and (c) boxes: a 4 x 3 grid of adjacent floor tiles (seams), walls meeting at corners,
// a stacked step, and seeded loose boxes.
std::vector<StaticBox> seamBoxes()
{
	std::vector<StaticBox> boxes;
	for (int i = 0; i < 4; ++i) {
		for (int k = 0; k < 3; ++k) {
			const float x = -4.0f + 2.0f * static_cast<float>(i);
			const float z = -3.0f + 2.0f * static_cast<float>(k);
			boxes.push_back({{x, 0.0f, z}, {x + 2.0f, 0.5f, z + 2.0f}});
		}
	}
	boxes.push_back({{-4.0f, 0.5f, -3.0f}, {-3.5f, 2.0f, 3.0f}}); // wall -x
	boxes.push_back({{-4.0f, 0.5f, -3.0f}, {4.0f, 2.0f, -2.5f}}); // wall -z, shares a corner with wall -x
	boxes.push_back({{3.5f, 0.5f, -2.5f}, {4.0f, 2.0f, 3.0f}}); // wall +x, meets wall -z
	boxes.push_back({{0.0f, 0.5f, 0.0f}, {2.0f, 1.0f, 2.0f}}); // step on the tiles
	boxes.push_back({{0.0f, 1.0f, 0.0f}, {1.0f, 1.5f, 1.0f}}); // stacked on the step
	boxes.push_back({{2.0f, 0.5f, 0.0f}, {3.0f, 1.0f, 1.0f}}); // touches the step side
	Lcg random(0x5EA75EA7ULL);
	while (boxes.size() < 24) {
		const float x = random.uniform(-3.0f, 2.5f);
		const float z = random.uniform(-2.0f, 2.0f);
		const float w = random.uniform(0.25f, 1.0f);
		const float h = random.uniform(0.25f, 1.25f);
		boxes.push_back({{x, 0.5f, z}, {x + w, 0.5f + h, z + w}});
	}
	return boxes;
}

std::vector<SphereBody> seamSpheres(std::uint64_t seed, std::size_t count)
{
	std::vector<SphereBody> spheres;
	// Spheres placed exactly over seams and corners first, so contact order between boxes matters.
	const std::array<std::array<float, 2>, 6> seams{{{-2.0f, -1.0f}, {0.0f, -1.0f}, {2.0f, 1.0f},
		{-2.0f, 1.0f}, {0.0f, 1.0f}, {2.0f, -1.0f}}};
	for (const auto& point : seams) {
		spheres.push_back({{point[0] + 0.05f, 1.5f, point[1] - 0.04f}, {}, 0.4f});
	}
	Lcg random(seed);
	while (spheres.size() < count) {
		SphereBody body{};
		body.position = {random.uniform(-3.5f, 3.5f), random.uniform(1.5f, 6.0f), random.uniform(-2.5f, 2.5f)};
		body.velocity = {random.uniform(-1.5f, 1.5f), random.uniform(-1.0f, 0.5f), random.uniform(-1.5f, 1.5f)};
		body.radius = random.uniform(0.15f, 0.5f);
		body.mass = random.uniform(0.25f, 3.0f);
		body.isStatic = spheres.size() % 17 == 16;
		if (body.isStatic) body.velocity = {0.0f, 0.0f, 0.0f};
		spheres.push_back(body);
	}
	return spheres;
}

bool seamScene(bool reversed, std::uint64_t& result, Counts& counts)
{
	std::vector<StaticBox> boxes = seamBoxes();
	if (reversed) boxes.assign(boxes.rbegin(), boxes.rend());
	const std::vector<SphereBody> spheres = seamSpheres(0xC0FFEE17ULL, 48);
	SimulationWorld world(boxes.size() + spheres.size(), dt, gravity, 4, 0.4f, 0.5f);
	for (const StaticBox& box : boxes) if (world.addStaticBox(box) == invalidBodyId) return false;
	for (const SphereBody& body : spheres) if (world.addSphere(body) == invalidBodyId) return false;
	counts = {spheres.size(), boxes.size()};
	return run(world, 300, noCommands, result);
}

// Scene (d): sleeping enabled, mixed spheres and boxes, host commands between steps.
bool sleepingScene(std::uint64_t& result, Counts& counts)
{
	std::vector<StaticBox> boxes = seamBoxes();
	boxes.resize(16);
	// The world has no friction, so spheres dropped from rest onto flat tiles are the ones that
	// settle and sleep; eight seeded spheres keep moving and wake them.
	std::vector<SphereBody> spheres;
	for (int i = 0; i < 6; ++i) {
		for (int k = 0; k < 4; ++k) {
			spheres.push_back({{-3.0f + 1.2f * static_cast<float>(i), 2.0f + 0.1f * static_cast<float>(k),
				-1.75f + 1.2f * static_cast<float>(k)}, {}, 0.3f});
		}
	}
	const std::vector<SphereBody> movers = seamSpheres(0xBADC0DE5ULL, 8);
	spheres.insert(spheres.end(), movers.begin(), movers.end());
	const SleepConfiguration sleep{true, 0.05f, 20};
	SimulationWorld world(boxes.size() + spheres.size() + 4, dt, gravity, 4, 0.2f, 0.5f, sleep);
	std::vector<BodyId> boxIds;
	std::vector<BodyId> sphereIds;
	for (const StaticBox& box : boxes) {
		boxIds.push_back(world.addStaticBox(box));
		if (boxIds.back() == invalidBodyId) return false;
	}
	for (const SphereBody& body : spheres) {
		sphereIds.push_back(world.addSphere(body));
		if (sphereIds.back() == invalidBodyId) return false;
	}
	counts = {spheres.size(), boxes.size()};
	auto commands = [&](SimulationWorld& w, unsigned int step) {
		switch (step) {
		case 149: {
			for (BodyId id : sphereIds) {
				bool asleep = false;
				if (w.isSphereSleeping(id, asleep) && asleep) ++counts.sleepingBeforeCommands;
			}
			return true;
		}
		case 150: return w.applySphereImpulse(sphereIds[3], {0.0f, 2.0f, 0.5f});
		case 170: return w.setSphereVelocity(sphereIds[7], {1.0f, 0.0f, -1.0f});
		case 190: return w.setSpherePosition(sphereIds[9], {0.25f, 3.0f, 0.25f});
		case 210: return w.removeSphere(sphereIds[11]);
		case 220: return w.addSphere({{-1.0f, 4.0f, -1.0f}, {}, 0.4f}) != invalidBodyId;
		case 240: return w.removeStaticBox(boxIds[5]);
		case 260: return w.addStaticBox({{-2.0f, 0.5f, -1.0f}, {0.0f, 1.0f, 1.0f}}) != invalidBodyId;
		case 280: return w.applySphereForceForStep(sphereIds[20], {5.0f, 30.0f, 0.0f});
		default: return true;
		}
	};
	return run(world, 400, commands, result);
}

}

int main()
{
	std::uint64_t street = 0, seams = 0, seamsReversed = 0, sleeping = 0;
	Counts a, b, c, d;
	CHECK(streetScene(street, a), "scene (a) street segment ran");
	CHECK(seamScene(false, seams, b), "scene (b) seam scene ran");
	CHECK(seamScene(true, seamsReversed, c), "scene (c) reversed seam scene ran");
	CHECK(sleepingScene(sleeping, d), "scene (d) sleeping scene ran");
	CHECK(a.spheres >= 12 && b.spheres >= 48 && b.boxes >= 24 && c.boxes == b.boxes, "scene sizes");
	CHECK(d.sleepingBeforeCommands > 0, "scene (d) has sleeping spheres before the commands");
	std::cout << "scene (d): " << d.sleepingBeforeCommands << " of " << d.spheres << " spheres asleep before the commands\n";
	CHECK(seams != seamsReversed, "box insertion order must change the seam scene result");

	int failures = 0;
	failures += report("scene (a) street segment, 16 spheres, 240 steps", street, goldenStreet);
	failures += report("scene (b) seams, 48 spheres, 24 boxes, 300 steps", seams, goldenSeams);
	failures += report("scene (c) seams, boxes reversed, 300 steps", seamsReversed, goldenSeamsReversed);
	failures += report("scene (d) sleeping with commands, 400 steps", sleeping, goldenSleeping);
	CHECK(failures == 0, failures << " golden hash mismatch(es); default step results changed");
	return 0;
}
