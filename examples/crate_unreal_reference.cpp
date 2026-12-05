#include "examples/street_crate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

// Milestone M5a acceptance reference. Runs street_crate::CrateScene directly (not through
// examples/crate_unreal_bridge) and writes the PEC crate state and the first projectile's position
// for the shots center (no offset), offcenter (+0.2 m) and offcenter_mirror (-0.2 m) at physics ticks
// 0..180 after the launch (tick 0 = right after the launch, before the first step). Every value is
// printed with %.17g; units and axes are PEC (metres, m/s, rad/s, +Y up, quaternion w, x, y, z). The
// Unreal automation tests (unreal/PECrateTest) read this file and convert it with their own matrix code.
//
// Usage: crate_unreal_reference [output.csv]   (default: CRATE_UNREAL_REFERENCE_CSV from the build)
// Exits 1 unless: the first contact tick (first tick with nonzero crate velocity) is 40 for every
// shot; the center shot's angular velocity is exactly zero on every tick; the off-center shot spins
// about PEC +Y and the mirrored shot about -Y (axis within 5 degrees, as tests/test_street_crate.cpp
// requires) with equal magnitude within 1e-3 relative.

#ifndef STREET_SEGMENT_GLB_PATH
#error "STREET_SEGMENT_GLB_PATH must be defined by the build"
#endif
#ifndef CRATE_UNREAL_REFERENCE_CSV
#error "CRATE_UNREAL_REFERENCE_CSV must be defined by the build"
#endif

namespace {

constexpr std::size_t ticks = 180;
constexpr std::size_t expectedContactTick = 40;
constexpr double pi = 3.14159265358979323846;

struct ShotSpec {
	const char* name;
	double offset; // metres along the starting camera's right vector; 0 = center preset
};

int fail(const std::string& message)
{
	std::fprintf(stderr, "FAIL: %s\n", message.c_str());
	return 1;
}

double length(const std::array<float, 3>& v)
{
	return std::sqrt(static_cast<double>(v[0]) * v[0] + static_cast<double>(v[1]) * v[1] + static_cast<double>(v[2]) * v[2]);
}

} // namespace

int main(int argc, char** argv)
{
	const std::string outputPath = argc > 1 ? argv[1] : CRATE_UNREAL_REFERENCE_CSV;
	street_asset::StreetAsset asset;
	std::string error;
	if (!street_asset::loadStreetAssetFile(STREET_SEGMENT_GLB_PATH, asset, error)) return fail("cannot load street asset: " + error);
	street_crate::CrateScene scene(std::move(asset));

	std::FILE* file = std::fopen(outputPath.c_str(), "wb");
	if (file == nullptr) return fail("cannot open " + outputPath + " for writing");
	std::fprintf(file,
		"shot,tick,crate_px,crate_py,crate_pz,crate_qw,crate_qx,crate_qy,crate_qz,crate_vx,crate_vy,crate_vz,"
		"crate_wx,crate_wy,crate_wz,projectile_count,projectile_px,projectile_py,projectile_pz\n");

	const ShotSpec shots[] = {{"center", 0.0}, {"offcenter", street_crate::offCenterOffset}, {"offcenter_mirror", -street_crate::offCenterOffset}};
	std::array<std::array<float, 3>, 3> finalSpin{};
	int status = 0;
	for (std::size_t s = 0; s < 3 && status == 0; ++s) {
		const ShotSpec& shot = shots[s];
		if (!scene.reset(error)) {
			status = fail(std::string(shot.name) + ": reset failed: " + error);
			break;
		}
		const street_crate::LaunchResult launched = shot.offset == 0.0 ? scene.fireCenter() : scene.fireOffCenter(shot.offset);
		if (launched != street_crate::LaunchResult::Launched) {
			status = fail(std::string(shot.name) + ": launch refused");
			break;
		}
		std::size_t contactTick = 0;
		for (std::size_t tick = 0; tick <= ticks; ++tick) {
			if (tick > 0 && !scene.step()) {
				status = fail(std::string(shot.name) + ": step failed at tick " + std::to_string(tick));
				break;
			}
			physics::experimental::DynamicBoxBody crate{};
			std::vector<physics::experimental::SphereSnapshot> projectiles;
			if (!scene.crate(crate) || !scene.projectiles(projectiles)) {
				status = fail(std::string(shot.name) + ": cannot read the scene");
				break;
			}
			const auto& p = crate.position;
			const auto& q = crate.orientation;
			const auto& v = crate.velocity;
			const auto& w = crate.angularVelocity;
			std::fprintf(file, "%s,%zu,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%zu", shot.name, tick,
				p[0], p[1], p[2], q[0], q[1], q[2], q[3], v[0], v[1], v[2], w[0], w[1], w[2], projectiles.size());
			if (projectiles.empty()) {
				std::fprintf(file, ",,,\n");
			} else {
				const auto& s0 = projectiles.front().body.position;
				std::fprintf(file, ",%.17g,%.17g,%.17g\n", s0[0], s0[1], s0[2]);
			}
			if (contactTick == 0 && (v[0] != 0.0f || v[1] != 0.0f || v[2] != 0.0f)) contactTick = tick;
			if (shot.offset == 0.0 && (w[0] != 0.0f || w[1] != 0.0f || w[2] != 0.0f)) {
				status = fail("center shot: angular velocity is not exactly zero at tick " + std::to_string(tick));
				break;
			}
			if (tick == ticks) finalSpin[s] = w;
		}
		if (status != 0) break;
		if (contactTick != expectedContactTick)
			status = fail(std::string(shot.name) + ": first contact tick " + std::to_string(contactTick) + ", expected 40");
		std::printf("%s: first contact tick %zu\n", shot.name, contactTick);
	}
	if (std::fclose(file) != 0 && status == 0) status = fail("cannot close " + outputPath);
	if (status != 0) return status;

	const double spin = length(finalSpin[1]);
	const double spinMirror = length(finalSpin[2]);
	const double axis = std::acos((std::min)(1.0, (std::max)(-1.0, finalSpin[1][1] / spin))); // angle to +Y
	const double axisMirror = std::acos((std::min)(1.0, (std::max)(-1.0, -finalSpin[2][1] / spinMirror))); // angle to -Y
	const double relative = std::fabs(spin - spinMirror) / spin;
	std::printf("offcenter: spin %.6f rad/s, axis error to +Y %.6f deg; offcenter_mirror: spin %.6f rad/s, axis error to -Y %.6f deg; "
				"relative difference %.3g\n",
		spin, axis * 180.0 / pi, spinMirror, axisMirror * 180.0 / pi, relative);
	if (!(spin > 0.0) || !(axis <= 5.0 * pi / 180.0)) return fail("offcenter shot does not spin about PEC +Y");
	if (!(spinMirror > 0.0) || !(axisMirror <= 5.0 * pi / 180.0)) return fail("offcenter_mirror shot does not spin about PEC -Y");
	if (!(relative <= 1e-3)) return fail("mirrored spin magnitude differs by more than 1e-3 relative");
	std::printf("wrote %s (3 shots x %zu ticks)\n", outputPath.c_str(), ticks + 1);
	return 0;
}
