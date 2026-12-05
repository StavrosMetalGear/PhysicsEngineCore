// Phase 23 Milestone M1: visible Windows OpenGL 1.1 street demo. Loads the Blender-authored street
// segment (assets/street/street_segment.glb) with street_asset::loadStreetAssetFile, adds its COL_
// boxes to a floor-disabled SimulationWorld, and draws the visual boxes, the collision outlines and
// two spheres. Window, message loop and drawing are adapted from examples/simulation_3d_window.cpp
// (that file is unchanged). Handoff and controls: examples/STREET_DEMO.md.
//
// Limits: experimental prototype; OpenGL 1.1 immediate mode, no shaders; visual boxes are drawn from
// their bounds only; no cross-platform determinism claim.
//
// Milestone M1b: --playground switches to the collision playground (examples/street_playground.h):
// same window, WGL setup, fixed-step loop, interpolation and drawing helpers; the scene, launch,
// reset and stepping are the street_playground API that tests/test_street_playground.cpp runs.
// Without --playground the program behaves as in M1.
//
// Milestone M4a: --crate switches to the rotating-crate scene (examples/street_crate.h): same window,
// fixed-step loop, camera keys and drawing helpers; reset, the center and off-center presets, free
// launches and stepping are the street_crate API that tests/test_street_crate.cpp runs. The crate is
// drawn from the simulated state only (position lerp and quaternion nlerp between steps).

#include "examples/street_asset.h"
#include "examples/street_crate.h"
#include "examples/street_demo_camera.h"
#include "examples/street_playground.h"
#include "experimental/SimulationWorld.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <gl/GL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <initializer_list>
#include <memory>
#include <string>
#include <vector>

#ifndef STREET_SEGMENT_GLB_PATH
#error "STREET_SEGMENT_GLB_PATH must be defined by the build"
#endif

namespace {

using namespace physics::experimental;
constexpr float fixedStep = 1.0f / 60.0f;
constexpr unsigned int maxStepsPerFrame = 8;
constexpr double holdSeconds = 1.0;
constexpr double titleIntervalSeconds = 0.2; // 5 title updates per second
constexpr float fallOutY = -50.0f;
constexpr UINT_PTR timerId = 1;
constexpr double pi = 3.14159265358979323846;
constexpr float sphereRadius = 0.5f;
constexpr std::array<float, 3> sphereASpawn{0.0f, 6.0f, 0.0f};
constexpr std::array<float, 3> sphereBSpawn{0.0f, 6.0f, 6.0f};

enum class BState { NotDropped, Falling, FellOut };

struct TrackedSphere {
	BodyId id = invalidBodyId;
	std::array<float, 3> previous{};
	std::array<float, 3> current{};
};

struct Demo {
	street_asset::StreetAsset asset;
	std::unique_ptr<SimulationWorld> world;
	std::vector<BodyId> boxIds; // parallel to asset.collisionBoxes
	TrackedSphere a;
	TrackedSphere b;
	BState bState = BState::NotDropped;
	double holdRemaining = holdSeconds;
	double accumulator = 0.0;
	double titleTimer = 0.0;
	street_demo::Camera camera = street_demo::initialCamera();
	HDC dc = nullptr;
	HGLRC context = nullptr;
	std::chrono::steady_clock::time_point previous = std::chrono::steady_clock::now();
	long long exitAfterFrames = -1; // -1: run until Escape or close
	long long framesRendered = 0;
	bool failed = false;
	// Playground mode only (--playground); unused otherwise.
	bool playground = false;
	std::unique_ptr<street_playground::Playground> play;
	std::vector<street_playground::BodyView> playPrevious; // before the last step (interpolation)
	std::vector<street_playground::BodyView> playCurrent; // after the last step or command
	float launchSpeed = street_playground::launchSpeedDefault;
	const char* lastLaunch = "none";
	long long autoLaunchFrame = -1; // -1: off; otherwise launch once when this frame is rendered
	// Crate mode only (--crate); unused otherwise.
	bool crate = false;
	std::unique_ptr<street_crate::CrateScene> crateScene;
	DynamicBoxBody cratePrevious{}; // before the last step (interpolation)
	DynamicBoxBody crateCurrent{}; // after the last step or command
	std::vector<SphereSnapshot> crateProjectilesPrevious;
	std::vector<SphereSnapshot> crateProjectilesCurrent;
	const char* crateLaunchNote = ""; // "" or " (blocked)" for the last launch attempt
	int autoShot = 0; // --auto-shot: 0 none, 1 center (key 1), 2 off-center (key 2)
};

bool spawnA(Demo& demo)
{
	demo.a.id = demo.world->addSphere({sphereASpawn, {0.0f, 0.0f, 0.0f}, sphereRadius});
	demo.a.previous = demo.a.current = sphereASpawn;
	demo.holdRemaining = holdSeconds;
	demo.accumulator = 0.0;
	return demo.a.id != invalidBodyId;
}

bool removeB(Demo& demo)
{
	if (demo.b.id == invalidBodyId) return true;
	const bool ok = demo.world->removeSphere(demo.b.id);
	demo.b.id = invalidBodyId;
	return ok;
}

bool dropB(Demo& demo)
{
	if (!removeB(demo)) return false;
	demo.b.id = demo.world->addSphere({sphereBSpawn, {0.0f, 0.0f, 0.0f}, sphereRadius});
	demo.b.previous = demo.b.current = sphereBSpawn;
	demo.bState = BState::Falling;
	return demo.b.id != invalidBodyId;
}

bool resetScene(Demo& demo)
{
	if (!removeB(demo)) return false;
	demo.bState = BState::NotDropped;
	if (demo.a.id != invalidBodyId && !demo.world->removeSphere(demo.a.id)) return false;
	demo.a.id = invalidBodyId;
	return spawnA(demo);
}

bool buildWorld(Demo& demo)
{
	demo.world = std::make_unique<SimulationWorld>(demo.asset.collisionBoxes.size() + 4, fixedStep,
		std::array<float, 3>{0.0f, -9.81f, 0.0f}, 4u, 0.0f, 0.0f, SleepConfiguration{}, BroadphaseConfiguration{},
		FloorConfiguration{false});
	demo.boxIds.clear();
	for (const auto& box : demo.asset.collisionBoxes) {
		const BodyId id = demo.world->addStaticBox(box.box);
		if (id == invalidBodyId) return false;
		demo.boxIds.push_back(id);
	}
	return spawnA(demo);
}

void releaseGraphics(HWND window, Demo& demo)
{
	if (demo.context) {
		wglMakeCurrent(nullptr, nullptr);
		wglDeleteContext(demo.context);
		demo.context = nullptr;
	}
	if (demo.dc) {
		ReleaseDC(window, demo.dc);
		demo.dc = nullptr;
	}
}

bool initializeGraphics(HWND window, Demo& demo)
{
	demo.dc = GetDC(window);
	if (!demo.dc) return false;
	PIXELFORMATDESCRIPTOR format{};
	format.nSize = sizeof(format);
	format.nVersion = 1;
	format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	format.iPixelType = PFD_TYPE_RGBA;
	format.cColorBits = 24;
	format.cDepthBits = 24;
	format.iLayerType = PFD_MAIN_PLANE;
	const int index = ChoosePixelFormat(demo.dc, &format);
	if (!index || !SetPixelFormat(demo.dc, index, &format)) return false;
	demo.context = wglCreateContext(demo.dc);
	if (!demo.context || !wglMakeCurrent(demo.dc, demo.context)) return false;
	glEnable(GL_DEPTH_TEST);
	glEnable(GL_NORMALIZE);
	glEnable(GL_LIGHT0);
	glEnable(GL_COLOR_MATERIAL);
	glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	glClearColor(0.72f, 0.84f, 0.95f, 1.0f);
	return true;
}

void drawSphere(float radius)
{
	constexpr int slices = 24;
	constexpr int stacks = 12;
	for (int stack = 0; stack < stacks; ++stack) {
		const double lower = -pi / 2.0 + pi * stack / stacks;
		const double upper = -pi / 2.0 + pi * (stack + 1) / stacks;
		glBegin(GL_TRIANGLE_STRIP);
		for (int slice = 0; slice <= slices; ++slice) {
			const double angle = 2.0 * pi * slice / slices;
			for (double latitude : {lower, upper}) {
				const float x = static_cast<float>(std::cos(latitude) * std::cos(angle));
				const float y = static_cast<float>(std::sin(latitude));
				const float z = static_cast<float>(std::cos(latitude) * std::sin(angle));
				glNormal3f(x, y, z);
				glVertex3f(radius * x, radius * y, radius * z);
			}
		}
		glEnd();
	}
}

// Unlit box with a fixed brightness per face (top brightest, bottom darkest).
void drawFilledBox(const std::array<float, 3>& lo, const std::array<float, 3>& hi, const std::array<float, 3>& color)
{
	auto shade = [&](float factor) { glColor3f(color[0] * factor, color[1] * factor, color[2] * factor); };
	glBegin(GL_QUADS);
	shade(1.0f); // +Y
	glVertex3f(lo[0], hi[1], lo[2]); glVertex3f(lo[0], hi[1], hi[2]); glVertex3f(hi[0], hi[1], hi[2]); glVertex3f(hi[0], hi[1], lo[2]);
	shade(0.45f); // -Y
	glVertex3f(lo[0], lo[1], lo[2]); glVertex3f(hi[0], lo[1], lo[2]); glVertex3f(hi[0], lo[1], hi[2]); glVertex3f(lo[0], lo[1], hi[2]);
	shade(0.85f); // +Z
	glVertex3f(lo[0], lo[1], hi[2]); glVertex3f(hi[0], lo[1], hi[2]); glVertex3f(hi[0], hi[1], hi[2]); glVertex3f(lo[0], hi[1], hi[2]);
	shade(0.6f); // -Z
	glVertex3f(lo[0], lo[1], lo[2]); glVertex3f(lo[0], hi[1], lo[2]); glVertex3f(hi[0], hi[1], lo[2]); glVertex3f(hi[0], lo[1], lo[2]);
	shade(0.72f); // +X
	glVertex3f(hi[0], lo[1], lo[2]); glVertex3f(hi[0], hi[1], lo[2]); glVertex3f(hi[0], hi[1], hi[2]); glVertex3f(hi[0], lo[1], hi[2]);
	shade(0.66f); // -X
	glVertex3f(lo[0], lo[1], lo[2]); glVertex3f(lo[0], lo[1], hi[2]); glVertex3f(lo[0], hi[1], hi[2]); glVertex3f(lo[0], hi[1], lo[2]);
	glEnd();
}

void drawWireBox(std::array<float, 3> lo, std::array<float, 3> hi)
{
	constexpr float inflate = 0.02f; // keeps outlines from z-fighting with the filled visual box
	for (std::size_t i = 0; i < 3; ++i) { lo[i] -= inflate; hi[i] += inflate; }
	const float xs[2] = {lo[0], hi[0]};
	const float ys[2] = {lo[1], hi[1]};
	const float zs[2] = {lo[2], hi[2]};
	glBegin(GL_LINES);
	for (int j = 0; j < 2; ++j) for (int k = 0; k < 2; ++k) {
		glVertex3f(lo[0], ys[j], zs[k]); glVertex3f(hi[0], ys[j], zs[k]);
		glVertex3f(xs[j], lo[1], zs[k]); glVertex3f(xs[j], hi[1], zs[k]);
		glVertex3f(xs[j], ys[k], lo[2]); glVertex3f(xs[j], ys[k], hi[2]);
	}
	glEnd();
}

std::array<float, 3> interpolate(const TrackedSphere& sphere, float alpha)
{
	std::array<float, 3> out{};
	for (std::size_t i = 0; i < 3; ++i) out[i] = sphere.previous[i] + (sphere.current[i] - sphere.previous[i]) * alpha;
	return out;
}

void drawBall(const std::array<float, 3>& position, float r, float g, float b)
{
	glColor3f(r, g, b);
	glPushMatrix();
	glTranslatef(position[0], position[1], position[2]);
	drawSphere(sphereRadius);
	glPopMatrix();
}

// ---- Playground mode (--playground). Scene, launch, reset and stepping are street_playground calls. ----

// Group sphere i uses groupColors[i]; projectiles use projectileColor (not in the group palette).
constexpr std::array<std::array<float, 3>, street_playground::groupColorCount> groupColors{{
	{0.90f, 0.15f, 0.15f}, {0.95f, 0.55f, 0.10f}, {0.95f, 0.85f, 0.10f}, {0.45f, 0.85f, 0.15f},
	{0.10f, 0.65f, 0.30f}, {0.10f, 0.75f, 0.75f}, {0.15f, 0.45f, 0.95f}, {0.35f, 0.20f, 0.85f},
	{0.60f, 0.35f, 0.15f}, {0.55f, 0.75f, 0.95f}}};
constexpr std::array<float, 3> projectileColor{0.95f, 0.10f, 0.75f};
constexpr float sleepingBrightness = 0.4f; // sleeping spheres are drawn at this fraction of their color
constexpr float groundHalfExtent = street_playground::cullDistance; // spheres beyond it are culled
constexpr float groundGridSpacing = 2.0f;
static_assert(street_playground::sphereRadius == sphereRadius, "drawBall draws the playground spheres at sphereRadius");

bool refreshPlaygroundBodies(Demo& demo)
{
	return demo.play->bodies(demo.playCurrent);
}

bool resetPlayground(Demo& demo, std::string& error)
{
	demo.playPrevious.clear();
	demo.playCurrent.clear();
	if (!demo.play->reset(error)) return false;
	demo.camera = street_playground::startCamera();
	demo.lastLaunch = "none";
	demo.accumulator = 0.0;
	demo.holdRemaining = 0.0; // no hold: the group is already asleep when the first frame is drawn
	if (!refreshPlaygroundBodies(demo)) {
		error = "could not read the playground spheres";
		return false;
	}
	demo.playPrevious = demo.playCurrent;
	return true;
}

// The Space action (also used by --auto-launch-frame). Blocked and TooHigh add nothing and are shown
// in the title; Failed is an error.
bool launchShot(Demo& demo)
{
	switch (demo.play->launch(demo.camera, demo.launchSpeed)) {
	case street_playground::LaunchResult::Launched: demo.lastLaunch = "launched"; break;
	case street_playground::LaunchResult::Blocked: demo.lastLaunch = "blocked (start point occupied)"; break;
	case street_playground::LaunchResult::TooHigh: demo.lastLaunch = "refused (camera too high)"; break;
	case street_playground::LaunchResult::Failed: return false;
	}
	demo.titleTimer = 0.0;
	return refreshPlaygroundBodies(demo);
}

bool stepPlayground(Demo& demo)
{
	if (!demo.play->step()) return false;
	demo.playPrevious.swap(demo.playCurrent);
	return refreshPlaygroundBodies(demo);
}

void drawGround()
{
	const float e = groundHalfExtent;
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(1.0f, 1.0f); // keeps the plane behind the road and building faces that touch Y=0
	glColor3f(0.48f, 0.58f, 0.42f);
	glBegin(GL_QUADS);
	glVertex3f(-e, 0.0f, -e); glVertex3f(-e, 0.0f, e); glVertex3f(e, 0.0f, e); glVertex3f(e, 0.0f, -e);
	glEnd();
	glDisable(GL_POLYGON_OFFSET_FILL);
	glColor3f(0.40f, 0.50f, 0.35f);
	glBegin(GL_LINES);
	for (float v = -e; v <= e; v += groundGridSpacing) {
		glVertex3f(v, 0.0f, -e); glVertex3f(v, 0.0f, e);
		glVertex3f(-e, 0.0f, v); glVertex3f(e, 0.0f, v);
	}
	glEnd();
}

void drawPlaygroundSpheres(const Demo& demo, float alpha)
{
	for (const auto& view : demo.playCurrent) {
		std::array<float, 3> position = view.body.position;
		for (const auto& before : demo.playPrevious) {
			if (before.id != view.id) continue;
			for (std::size_t i = 0; i < 3; ++i) position[i] = before.body.position[i] + (position[i] - before.body.position[i]) * alpha;
			break;
		}
		const std::array<float, 3>& color = view.role == street_playground::Role::Projectile ? projectileColor : groupColors[view.colorIndex];
		const float brightness = view.sleeping ? sleepingBrightness : 1.0f;
		drawBall(position, color[0] * brightness, color[1] * brightness, color[2] * brightness);
	}
}

// Screen-space crosshair at the window center (the launch direction), drawn after the 3D scene.
void drawCrosshair(int width, int height)
{
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0.0, width, 0.0, height, -1.0, 1.0);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glDisable(GL_DEPTH_TEST);
	const float cx = width / 2.0f;
	const float cy = height / 2.0f;
	constexpr float arm = 10.0f;
	constexpr float gap = 3.0f;
	glLineWidth(2.0f);
	glColor3f(0.05f, 0.05f, 0.05f);
	glBegin(GL_LINES);
	glVertex2f(cx - arm, cy); glVertex2f(cx - gap, cy);
	glVertex2f(cx + gap, cy); glVertex2f(cx + arm, cy);
	glVertex2f(cx, cy - arm); glVertex2f(cx, cy - gap);
	glVertex2f(cx, cy + gap); glVertex2f(cx, cy + arm);
	glEnd();
	glLineWidth(1.0f);
	glEnable(GL_DEPTH_TEST);
}

bool updatePlaygroundTitle(HWND window, const Demo& demo)
{
	std::size_t awake = 0;
	for (const auto& view : demo.playCurrent) awake += view.sleeping ? 0u : 1u;
	char text[400]{};
	std::snprintf(text, sizeof(text),
		"Street playground - spheres %zu | projectiles %zu/%zu | awake %zu | speed %.0f m/s | shots %zu | last shot %s"
		" | Space launch, Z/X speed -/+, WASD move, PgUp/PgDn up/down, arrows look, R reset, Esc quit",
		demo.playCurrent.size(), demo.play->projectileIds().size(), street_playground::maxProjectiles, awake,
		static_cast<double>(demo.launchSpeed), demo.play->shotsSinceReset(), demo.lastLaunch);
	return SetWindowTextA(window, text) != FALSE;
}

// Playground keys (WM_KEYDOWN, so only while the window has focus). False on an error.
bool playgroundKey(Demo& demo, WPARAM key, bool firstPress)
{
	if (!firstPress) return true; // auto-repeat is ignored
	if (key == VK_SPACE) return launchShot(demo);
	if (key == 'R') {
		std::string error;
		if (!resetPlayground(demo, error)) return false;
	} else if (key == 'Z') {
		demo.launchSpeed = street_playground::clampLaunchSpeed(demo.launchSpeed - street_playground::launchSpeedStep);
	} else if (key == 'X') {
		demo.launchSpeed = street_playground::clampLaunchSpeed(demo.launchSpeed + street_playground::launchSpeedStep);
	} else {
		return true;
	}
	demo.titleTimer = 0.0;
	return true;
}

// ---- Crate mode (--crate). Scene, presets, launch, reset and stepping are street_crate calls. ----

// Crate faces in the crate's local frame: six distinguishable colors, plus a white stripe that runs
// around the local X axis (across +Y, +Z, -Y and -Z) off the face center, so the stripe crosses the
// +Z face the starting camera sees and any quarter turn changes what is visible.
constexpr std::array<float, 3> cratePosXColor{0.85f, 0.18f, 0.18f}; // red
constexpr std::array<float, 3> crateNegXColor{0.15f, 0.72f, 0.78f}; // cyan
constexpr std::array<float, 3> cratePosYColor{0.95f, 0.85f, 0.15f}; // yellow
constexpr std::array<float, 3> crateNegYColor{0.45f, 0.28f, 0.70f}; // purple
constexpr std::array<float, 3> cratePosZColor{0.18f, 0.38f, 0.90f}; // blue (faces the starting camera)
constexpr std::array<float, 3> crateNegZColor{0.95f, 0.55f, 0.12f}; // orange
constexpr std::array<float, 3> crateStripeColor{0.97f, 0.97f, 0.97f}; // white
constexpr float crateStripeLow = 0.15f; // stripe spans local x in [low, high] * half extent
constexpr float crateStripeHigh = 0.45f;
constexpr float crateStripeLift = 1.004f; // stripe and edges sit just outside the faces (no z-fighting)
static_assert(street_crate::cullDistance == street_playground::cullDistance, "drawGround uses the playground cull distance");

bool refreshCrateBodies(Demo& demo)
{
	return demo.crateScene->crate(demo.crateCurrent) && demo.crateScene->projectiles(demo.crateProjectilesCurrent);
}

// Rebuilds the scene and restores the starting camera (R, and the first half of keys 1 and 2).
bool resetCrate(Demo& demo, std::string& error)
{
	demo.crateProjectilesPrevious.clear();
	demo.crateProjectilesCurrent.clear();
	if (!demo.crateScene->reset(error)) return false;
	demo.camera = street_crate::startCamera();
	demo.crateLaunchNote = "";
	demo.accumulator = 0.0;
	demo.holdRemaining = 0.0; // no hold: the crate floats at rest until a shot
	if (!refreshCrateBodies(demo)) {
		error = "could not read the crate scene bodies";
		return false;
	}
	demo.cratePrevious = demo.crateCurrent;
	demo.crateProjectilesPrevious = demo.crateProjectilesCurrent;
	return true;
}

// Shared by keys 1, 2 and Space: Blocked adds nothing and is shown in the title; Failed is an error.
bool finishCrateLaunch(Demo& demo, street_crate::LaunchResult result)
{
	if (result == street_crate::LaunchResult::Failed) return false;
	demo.crateLaunchNote = result == street_crate::LaunchResult::Blocked ? " (blocked)" : "";
	demo.titleTimer = 0.0;
	return refreshCrateBodies(demo);
}

// Key 1 (shot 1) and key 2 (shot 2), also used by --auto-shot: always from a reset scene and the
// starting camera, so the two presets are repeatable from the keyboard.
bool crateShot(Demo& demo, int shot)
{
	std::string error;
	if (!resetCrate(demo, error)) return false;
	return finishCrateLaunch(demo, shot == 1 ? demo.crateScene->fireCenter() : demo.crateScene->fireOffCenter());
}

bool stepCrate(Demo& demo)
{
	if (!demo.crateScene->step()) return false;
	demo.cratePrevious = demo.crateCurrent;
	demo.crateProjectilesPrevious.swap(demo.crateProjectilesCurrent);
	return refreshCrateBodies(demo);
}

void drawCrateCube(float h)
{
	auto quad = [](const std::array<float, 3>& color, std::initializer_list<std::array<float, 3>> corners) {
		glColor3f(color[0], color[1], color[2]);
		for (const auto& c : corners) glVertex3f(c[0], c[1], c[2]);
	};
	glBegin(GL_QUADS);
	quad(cratePosXColor, {{h, -h, -h}, {h, h, -h}, {h, h, h}, {h, -h, h}});
	quad(crateNegXColor, {{-h, -h, -h}, {-h, -h, h}, {-h, h, h}, {-h, h, -h}});
	quad(cratePosYColor, {{-h, h, -h}, {-h, h, h}, {h, h, h}, {h, h, -h}});
	quad(crateNegYColor, {{-h, -h, -h}, {h, -h, -h}, {h, -h, h}, {-h, -h, h}});
	quad(cratePosZColor, {{-h, -h, h}, {h, -h, h}, {h, h, h}, {-h, h, h}});
	quad(crateNegZColor, {{-h, -h, -h}, {-h, h, -h}, {h, h, -h}, {h, -h, -h}});
	// Stripe around the local X axis, lifted just outside the four faces it crosses.
	const float s = h * crateStripeLift;
	const float x0 = h * crateStripeLow;
	const float x1 = h * crateStripeHigh;
	quad(crateStripeColor, {{x0, s, -s}, {x0, s, s}, {x1, s, s}, {x1, s, -s}}); // +Y
	quad(crateStripeColor, {{x0, -s, -s}, {x1, -s, -s}, {x1, -s, s}, {x0, -s, s}}); // -Y
	quad(crateStripeColor, {{x0, -s, s}, {x1, -s, s}, {x1, s, s}, {x0, s, s}}); // +Z
	quad(crateStripeColor, {{x0, -s, -s}, {x0, s, -s}, {x1, s, -s}, {x1, -s, -s}}); // -Z
	glEnd();
	// Dark edges.
	glColor3f(0.08f, 0.08f, 0.08f);
	glLineWidth(2.0f);
	glBegin(GL_LINES);
	for (int j = -1; j <= 1; j += 2) for (int k = -1; k <= 1; k += 2) {
		glVertex3f(-s, j * s, k * s); glVertex3f(s, j * s, k * s);
		glVertex3f(j * s, -s, k * s); glVertex3f(j * s, s, k * s);
		glVertex3f(j * s, k * s, -s); glVertex3f(j * s, k * s, s);
	}
	glEnd();
	glLineWidth(1.0f);
}

// The crate from the simulated state only: position lerp and orientation nlerp (normalized linear
// interpolation, shorter path) between the last two steps, through street_crate::poseMatrix.
void drawCrate(const Demo& demo, float alpha)
{
	const DynamicBoxBody& before = demo.cratePrevious;
	const DynamicBoxBody& after = demo.crateCurrent;
	street_demo::Vec3 position{};
	for (std::size_t i = 0; i < 3; ++i) position[i] = before.position[i] + (static_cast<double>(after.position[i]) - before.position[i]) * alpha;
	const std::array<double, 4> q = street_crate::nlerp(before.orientation, after.orientation, alpha);
	const std::array<float, 4> orientation{static_cast<float>(q[0]), static_cast<float>(q[1]), static_cast<float>(q[2]), static_cast<float>(q[3])};
	const street_demo::Matrix4 pose = street_crate::poseMatrix(orientation, position);
	glPushMatrix();
	glMultMatrixd(pose.data());
	drawCrateCube(after.halfExtents[0]);
	glPopMatrix();
}

void drawCrateProjectiles(const Demo& demo, float alpha)
{
	for (const auto& now : demo.crateProjectilesCurrent) {
		std::array<float, 3> position = now.body.position;
		for (const auto& before : demo.crateProjectilesPrevious) {
			if (before.id != now.id) continue;
			for (std::size_t i = 0; i < 3; ++i) position[i] = before.body.position[i] + (position[i] - before.body.position[i]) * alpha;
			break;
		}
		glColor3f(projectileColor[0], projectileColor[1], projectileColor[2]);
		glPushMatrix();
		glTranslatef(position[0], position[1], position[2]);
		drawSphere(now.body.radius);
		glPopMatrix();
	}
}

bool updateCrateTitle(HWND window, const Demo& demo)
{
	const DynamicBoxBody& c = demo.crateCurrent;
	const double speed = std::sqrt(static_cast<double>(c.velocity[0]) * c.velocity[0] + static_cast<double>(c.velocity[1]) * c.velocity[1]
		+ static_cast<double>(c.velocity[2]) * c.velocity[2]);
	const double spin = std::sqrt(static_cast<double>(c.angularVelocity[0]) * c.angularVelocity[0]
		+ static_cast<double>(c.angularVelocity[1]) * c.angularVelocity[1] + static_cast<double>(c.angularVelocity[2]) * c.angularVelocity[2]);
	char text[400]{};
	std::snprintf(text, sizeof(text),
		"Street crate - crate speed %.2f m/s | spin %.2f rad/s (%.2f turns/s) | last shot %s%s | projectiles %zu/%zu"
		" | 1 center shot, 2 off-center shot, Space launch, WASD move, PgUp/PgDn up/down, arrows look, R reset, Esc quit",
		speed, spin, spin / (2.0 * pi), street_crate::shotName(demo.crateScene->lastShot()), demo.crateLaunchNote,
		demo.crateScene->projectileIds().size(), street_crate::maxProjectiles);
	return SetWindowTextA(window, text) != FALSE;
}

// Crate keys (WM_KEYDOWN, so only while the window has focus). False on an error.
bool crateKey(Demo& demo, WPARAM key, bool firstPress)
{
	if (!firstPress) return true; // auto-repeat is ignored
	if (key == '1') return crateShot(demo, 1);
	if (key == '2') return crateShot(demo, 2);
	if (key == VK_SPACE) return finishCrateLaunch(demo, demo.crateScene->launch(demo.camera));
	if (key == 'R') {
		std::string error;
		if (!resetCrate(demo, error)) return false;
		demo.titleTimer = 0.0;
	}
	return true;
}

bool render(HWND window, Demo& demo)
{
	if (!wglMakeCurrent(demo.dc, demo.context)) return false;
	RECT client{};
	if (!GetClientRect(window, &client)) return false;
	const int width = (std::max)(1L, client.right - client.left);
	const int height = (std::max)(1L, client.bottom - client.top);
	glViewport(0, 0, width, height);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	const double aspect = static_cast<double>(width) / height;
	glMatrixMode(GL_PROJECTION);
	const street_demo::Matrix4 projection = street_demo::projectionMatrix(street_demo::demoProjection(), aspect);
	glLoadMatrixd(projection.data());
	glMatrixMode(GL_MODELVIEW);
	const street_demo::Matrix4 view = street_demo::viewMatrix(demo.camera);
	glLoadMatrixd(view.data());
	const GLfloat light[] = {0.3f, 1.0f, 0.5f, 0.0f};
	glLightfv(GL_LIGHT0, GL_POSITION, light);

	// Visual boxes (no floor plane or grid: the world has no floor).
	glDisable(GL_LIGHTING);
	if (demo.playground) drawGround(); // playground only: its world keeps the Y=0 floor
	if (demo.crate) drawGround(); // crate mode: its world also keeps the Y=0 floor (spheres only)
	for (const auto& box : demo.asset.visualBoxes) {
		std::array<float, 3> color{0.7f, 0.7f, 0.7f};
		if (box.name == "Road") color = {0.55f, 0.55f, 0.57f};
		else if (box.name == "Building") color = {0.82f, 0.71f, 0.52f};
		drawFilledBox(box.minimum, box.maximum, color);
	}
	glColor3f(0.1f, 0.1f, 0.1f);
	glLineWidth(1.0f);
	for (const auto& box : demo.asset.collisionBoxes) drawWireBox(box.box.minimum, box.box.maximum);

	glEnable(GL_LIGHTING);
	const float alpha = demo.holdRemaining > 0.0 ? 0.0f : static_cast<float>(std::clamp(demo.accumulator / fixedStep, 0.0, 1.0));
	if (demo.playground) drawPlaygroundSpheres(demo, alpha);
	if (demo.crate) drawCrateProjectiles(demo, alpha);
	if (demo.a.id != invalidBodyId) drawBall(interpolate(demo.a, alpha), 0.12f, 0.35f, 0.92f);
	if (demo.b.id != invalidBodyId) drawBall(interpolate(demo.b, alpha), 0.95f, 0.55f, 0.1f);
	glDisable(GL_LIGHTING);
	if (demo.crate) drawCrate(demo, alpha); // unlit: fixed face colors
	if (demo.playground) drawCrosshair(width, height);
	if (demo.crate) drawCrosshair(width, height);
	if (SwapBuffers(demo.dc) == FALSE) return false;
	++demo.framesRendered;
	return true;
}

std::string touchingBoxName(const Demo& demo, const SphereBody& body)
{
	BodyId hits[8]{};
	std::size_t total = 0;
	if (!demo.world->queryBoxesSphere(body.position, body.radius * 1.01f, hits, 8, total) || total == 0) return "none";
	for (std::size_t i = 0; i < demo.boxIds.size(); ++i)
		if (demo.boxIds[i] == hits[0]) return demo.asset.collisionBoxes[i].name;
	return "none";
}

bool updateTitle(HWND window, const Demo& demo)
{
	if (demo.playground) return updatePlaygroundTitle(window, demo);
	if (demo.crate) return updateCrateTitle(window, demo);
	char text[256]{};
	SphereBody a{};
	if (!demo.world->getSphere(demo.a.id, a)) return false;
	const std::string boxName = touchingBoxName(demo, a);
	char bText[48]{};
	if (demo.bState == BState::NotDropped) std::snprintf(bText, sizeof(bText), "not dropped");
	else if (demo.bState == BState::FellOut) std::snprintf(bText, sizeof(bText), "fell out of the world");
	else {
		SphereBody b{};
		if (!demo.world->getSphere(demo.b.id, b)) return false;
		std::snprintf(bText, sizeof(bText), "y=%.2f", b.position[1]);
	}
	std::snprintf(text, sizeof(text), "Street demo - A y=%.2f on %s | B %s | WASD move, PgUp/PgDn up/down, arrows look, F drop B, R reset, Esc quit",
		a.position[1], boxName.c_str(), bText);
	return SetWindowTextA(window, text) != FALSE;
}

bool stepOnce(Demo& demo)
{
	if (demo.playground) return stepPlayground(demo);
	if (demo.crate) return stepCrate(demo);
	if (!demo.world->step()) return false;
	SphereBody body{};
	if (!demo.world->getSphere(demo.a.id, body)) return false;
	demo.a.previous = demo.a.current;
	demo.a.current = body.position;
	if (demo.b.id != invalidBodyId) {
		if (!demo.world->getSphere(demo.b.id, body)) return false;
		demo.b.previous = demo.b.current;
		demo.b.current = body.position;
		if (body.position[1] < fallOutY) {
			if (!removeB(demo)) return false;
			demo.bState = BState::FellOut;
		}
	}
	return true;
}

bool keyDown(int key) { return (GetKeyState(key) & 0x8000) != 0; }

bool update(HWND window, Demo& demo)
{
	const auto now = std::chrono::steady_clock::now();
	const double elapsed = std::clamp(std::chrono::duration<double>(now - demo.previous).count(), 0.0, 0.1);
	demo.previous = now;

	if (GetFocus() == window) {
		const double forward = static_cast<double>(keyDown('W')) - static_cast<double>(keyDown('S'));
		const double strafe = static_cast<double>(keyDown('D')) - static_cast<double>(keyDown('A'));
		const double up = static_cast<double>(keyDown(VK_PRIOR)) - static_cast<double>(keyDown(VK_NEXT));
		const double yaw = static_cast<double>(keyDown(VK_RIGHT)) - static_cast<double>(keyDown(VK_LEFT));
		const double pitch = static_cast<double>(keyDown(VK_UP)) - static_cast<double>(keyDown(VK_DOWN));
		street_demo::moveCamera(demo.camera, forward, strafe, up, yaw, pitch, elapsed);
	}

	double simulationTime = elapsed;
	if (demo.holdRemaining > 0.0) {
		demo.holdRemaining -= simulationTime;
		simulationTime = demo.holdRemaining < 0.0 ? -demo.holdRemaining : 0.0;
		if (demo.holdRemaining < 0.0) demo.holdRemaining = 0.0;
	}
	if (demo.holdRemaining <= 0.0) {
		demo.accumulator += simulationTime;
		unsigned int steps = 0;
		while (demo.accumulator >= fixedStep && steps < maxStepsPerFrame) {
			if (!stepOnce(demo)) return false;
			demo.accumulator -= fixedStep;
			++steps;
		}
		if (demo.accumulator >= fixedStep) demo.accumulator = std::fmod(demo.accumulator, static_cast<double>(fixedStep));
	}

	demo.titleTimer -= elapsed;
	if (demo.titleTimer <= 0.0) {
		if (!updateTitle(window, demo)) return false;
		demo.titleTimer = titleIntervalSeconds;
	}
	InvalidateRect(window, nullptr, FALSE);
	return true;
}

void fail(HWND window, Demo& demo)
{
	demo.failed = true;
	KillTimer(window, timerId);
	MessageBoxW(window, L"The street demo could not update or render and will close.", L"Street demo error", MB_OK | MB_ICONERROR);
	DestroyWindow(window);
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE) {
		const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
	}
	auto* demo = reinterpret_cast<Demo*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	switch (message) {
	case WM_CREATE:
		if (!initializeGraphics(window, *demo) || !SetTimer(window, timerId, 16, nullptr)) {
			releaseGraphics(window, *demo);
			return -1;
		}
		demo->previous = std::chrono::steady_clock::now();
		return 0;
	case WM_TIMER:
		if (wParam == timerId && !update(window, *demo)) fail(window, *demo);
		return 0;
	case WM_KEYDOWN: {
		const bool firstPress = (lParam & (static_cast<LPARAM>(1) << 30)) == 0;
		if (wParam == VK_ESCAPE) DestroyWindow(window);
		else if (demo->playground) { if (!playgroundKey(*demo, wParam, firstPress)) fail(window, *demo); }
		else if (demo->crate) { if (!crateKey(*demo, wParam, firstPress)) fail(window, *demo); }
		else if (wParam == 'R' && firstPress) { if (!resetScene(*demo)) fail(window, *demo); else demo->titleTimer = 0.0; }
		else if (wParam == 'F' && firstPress) { if (!dropB(*demo)) fail(window, *demo); else demo->titleTimer = 0.0; }
		return 0;
	}
	case WM_ERASEBKGND: return 1;
	case WM_PAINT: {
		PAINTSTRUCT paint{};
		BeginPaint(window, &paint);
		const bool ok = render(window, *demo);
		EndPaint(window, &paint);
		if (!ok) fail(window, *demo);
		else if (demo->playground && demo->framesRendered == demo->autoLaunchFrame && !launchShot(*demo)) fail(window, *demo);
		else if (demo->crate && demo->framesRendered == demo->autoLaunchFrame && !crateShot(*demo, demo->autoShot)) fail(window, *demo);
		else if (demo->exitAfterFrames >= 0 && demo->framesRendered >= demo->exitAfterFrames) DestroyWindow(window);
		return 0;
	}
	case WM_DESTROY:
		KillTimer(window, timerId);
		releaseGraphics(window, *demo);
		PostQuitMessage(0);
		return 0;
	default: return DefWindowProcW(window, message, wParam, lParam);
	}
}

std::string narrow(const wchar_t* text)
{
	const int size = WideCharToMultiByte(CP_ACP, 0, text, -1, nullptr, 0, nullptr, nullptr);
	if (size <= 1) return {};
	std::string out(static_cast<std::size_t>(size), '\0');
	WideCharToMultiByte(CP_ACP, 0, text, -1, out.data(), size, nullptr, nullptr);
	out.resize(static_cast<std::size_t>(size) - 1);
	return out;
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
	Demo demo;
	std::string path = STREET_SEGMENT_GLB_PATH;
	bool usageError = false;
	for (int i = 1; i < __argc; ++i) {
		const wchar_t* argument = __wargv[i];
		if (std::wcscmp(argument, L"--exit-after-frames") == 0) {
			wchar_t* end = nullptr;
			const long long frames = i + 1 < __argc ? std::wcstoll(__wargv[i + 1], &end, 10) : -1;
			if (i + 1 >= __argc || end == __wargv[i + 1] || *end != L'\0' || frames < 0) {
				MessageBoxW(nullptr, L"--exit-after-frames needs a nonnegative integer.", L"Street demo error", MB_OK | MB_ICONERROR);
				return 1;
			}
			demo.exitAfterFrames = frames;
			++i;
		} else if (std::wcscmp(argument, L"--playground") == 0) {
			demo.playground = true;
		} else if (std::wcscmp(argument, L"--auto-launch-frame") == 0) {
			wchar_t* end = nullptr;
			const long long frame = i + 1 < __argc ? std::wcstoll(__wargv[i + 1], &end, 10) : -1;
			if (i + 1 >= __argc || end == __wargv[i + 1] || *end != L'\0' || frame < 1) {
				MessageBoxW(nullptr, L"--auto-launch-frame needs a positive integer.", L"Street demo error", MB_OK | MB_ICONERROR);
				return 1;
			}
			demo.autoLaunchFrame = frame;
			++i;
		} else if (std::wcscmp(argument, L"--crate") == 0) {
			demo.crate = true;
		} else if (std::wcscmp(argument, L"--auto-shot") == 0) {
			const wchar_t* value = i + 1 < __argc ? __wargv[i + 1] : L"";
			if (std::wcscmp(value, L"center") == 0) demo.autoShot = 1;
			else if (std::wcscmp(value, L"offcenter") == 0) demo.autoShot = 2;
			else {
				MessageBoxW(nullptr, L"--auto-shot needs center or offcenter.", L"Street demo error", MB_OK | MB_ICONERROR);
				return 1;
			}
			++i;
		} else if (i == 1) {
			path = narrow(argument);
		} else {
			usageError = true;
			break;
		}
	}
	if (usageError || (demo.playground && demo.crate)) {
		MessageBoxW(nullptr, L"Usage: street_demo.exe [path.glb] [--exit-after-frames N] [--playground [--auto-launch-frame N]]"
			L" [--crate [--auto-shot center|offcenter --auto-launch-frame N]] (--playground and --crate cannot be combined)",
			L"Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}
	if (demo.autoLaunchFrame >= 0 && !demo.playground && !demo.crate) {
		MessageBoxW(nullptr, L"--auto-launch-frame needs --playground or --crate.", L"Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}
	if (demo.autoShot != 0 && !demo.crate) {
		MessageBoxW(nullptr, L"--auto-shot needs --crate.", L"Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}
	if (demo.crate && (demo.autoShot != 0) != (demo.autoLaunchFrame >= 0)) {
		MessageBoxW(nullptr, L"In --crate mode, --auto-shot and --auto-launch-frame are used together.", L"Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}

	std::string error;
	if (!street_asset::loadStreetAssetFile(path, demo.asset, error)) {
		const std::string text = "Could not load the street asset:\n" + path + "\n\n" + error;
		MessageBoxA(nullptr, text.c_str(), "Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}
	if (demo.playground) {
		demo.play = std::make_unique<street_playground::Playground>(demo.asset);
		if (!resetPlayground(demo, error)) {
			const std::string text = "Could not set up the collision playground:\n" + error;
			MessageBoxA(nullptr, text.c_str(), "Street demo error", MB_OK | MB_ICONERROR);
			return 1;
		}
	} else if (demo.crate) {
		demo.crateScene = std::make_unique<street_crate::CrateScene>(demo.asset);
		if (!resetCrate(demo, error)) {
			const std::string text = "Could not set up the crate scene:\n" + error;
			MessageBoxA(nullptr, text.c_str(), "Street demo error", MB_OK | MB_ICONERROR);
			return 1;
		}
	} else if (!buildWorld(demo)) {
		MessageBoxW(nullptr, L"Could not add the street boxes or spheres to the simulation world.", L"Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}

	WNDCLASSW windowClass{};
	windowClass.style = CS_OWNDC;
	windowClass.lpfnWndProc = windowProc;
	windowClass.hInstance = instance;
	windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
	windowClass.lpszClassName = L"PhysicsEngineCorePhase23StreetDemo";
	if (!RegisterClassW(&windowClass)) return 1;
	HWND window = CreateWindowExW(0, windowClass.lpszClassName, L"Street demo",
		WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 720, nullptr, nullptr, instance, &demo);
	if (!window) {
		MessageBoxW(nullptr, L"Unable to create the OpenGL street demo window.", L"Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}
	if (!updateTitle(window, demo)) { DestroyWindow(window); return 1; }
	ShowWindow(window, showCommand);
	UpdateWindow(window);
	MSG message{};
	int result = 0;
	while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) {
		TranslateMessage(&message);
		DispatchMessageW(&message);
	}
	return result == -1 || demo.failed ? 1 : 0;
}
