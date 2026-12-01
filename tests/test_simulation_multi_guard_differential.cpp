#include "examples/simulation_multi_chunk_guard.h"

#include <cmath>
#include <cstdint>
#include <iostream>

using namespace simulation_multi_chunk_guard;
#define CHECK(condition, message) do { if (!(condition)) { std::cerr << "FAIL: " << message << '\n'; return 1; } } while (false)

static bool same(const SphereSnapshot& a, const SphereSnapshot& b)
{
	return a.id == b.id && a.body.position == b.body.position && a.body.velocity == b.body.velocity &&
		a.body.radius == b.body.radius && a.body.mass == b.body.mass && a.body.isStatic == b.body.isStatic;
}

int main()
{
	std::uint32_t seed = 0x72657374; std::size_t accepted = 0, paused = 0;
	for (int run = 0; run < 1200; ++run) {
		SimulationWorld guarded(5, 0.125f, {}, 4), reference(5, 0.125f, {}, 4);
		Chunk a{{SphereBody{{-30.0f, 3.0f, 0.0f}, {}, 0.5f, true}, SphereBody{{30.0f, 3.0f, 0.0f}, {}, 0.5f, true}}};
		Chunk b = a;
		for (int i = 0; i < 3; ++i) {
			seed = seed * 1664525u + 1013904223u;
			const float x = static_cast<float>(static_cast<int>(seed % 1801) - 900) / 100.0f;
			seed = seed * 1664525u + 1013904223u;
			const float v = static_cast<float>(static_cast<int>(seed % 801) - 400) / 100.0f;
			SphereBody body{{x, 3.0f, static_cast<float>(i)}, {v, 0.0f, 0.0f}, 0.25f};
			CHECK(guarded.addSphere(body) == reference.addSphere(body), "matching ids");
		}
		CHECK(load(guarded, a) && load(reference, b), "chunks loaded");
		std::array<SphereSnapshot, 5> before{}, actual{}, expected{}; std::size_t n = 0, m = 0, k = 0;
		CHECK(guarded.copySpheres(before.data(), before.size(), n), "snapshot before");
		const auto result = guardedStep(guarded, a, -8.0f, 8.0f, 0.4f);
		CHECK(guarded.copySpheres(actual.data(), actual.size(), m) && n == m, "snapshot after");
		if (result == Result::Paused) {
			++paused; CHECK(guarded.stepCount() == 0, "paused tick");
			for (std::size_t i = 0; i < n; ++i) CHECK(same(before[i], actual[i]), "paused state unchanged");
		} else {
			++accepted; CHECK(result == Result::Stepped && reference.step() && guarded.stepCount() == 1 &&
				reference.copySpheres(expected.data(), expected.size(), k) && k == n, "accepted reference step");
			for (std::size_t i = 0; i < n; ++i) {
				CHECK(same(actual[i], expected[i]), "matches exhaustive world");
				if (!actual[i].body.isStatic) CHECK(static_cast<double>(actual[i].body.position[0]) - actual[i].body.radius > -8.0 &&
					static_cast<double>(actual[i].body.position[0]) + actual[i].body.radius < 8.0 &&
					std::fabs(static_cast<double>(actual[i].body.position[0]) - before[i].body.position[0]) <= 0.4,
					"accepted bounds and displacement");
			}
		}
	}
	CHECK(accepted && paused, "both outcomes exercised");
	std::cout << "Multi-body differential checks passed: " << accepted << " stepped, " << paused << " paused.\n";
	return 0;
}
