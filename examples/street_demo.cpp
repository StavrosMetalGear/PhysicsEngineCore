// Phase 23 Milestone M1: visible Windows OpenGL 1.1 street demo. Loads the Blender-authored street
// segment (assets/street/street_segment.glb) with street_asset::loadStreetAssetFile, adds its COL_
// boxes to a floor-disabled SimulationWorld, and draws the visual boxes, the collision outlines and
// two spheres. Window, message loop and drawing are adapted from examples/simulation_3d_window.cpp
// (that file is unchanged). Handoff and controls: examples/STREET_DEMO.md.
//
// Limits: experimental prototype; OpenGL 1.1 immediate mode, no shaders; visual boxes are drawn from
// their bounds only; no cross-platform determinism claim.

#include "examples/street_asset.h"
#include "examples/street_demo_camera.h"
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
	if (demo.a.id != invalidBodyId) drawBall(interpolate(demo.a, alpha), 0.12f, 0.35f, 0.92f);
	if (demo.b.id != invalidBodyId) drawBall(interpolate(demo.b, alpha), 0.95f, 0.55f, 0.1f);
	glDisable(GL_LIGHTING);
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
		} else if (i == 1) {
			path = narrow(argument);
		} else {
			MessageBoxW(nullptr, L"Usage: street_demo.exe [path.glb] [--exit-after-frames N]", L"Street demo error", MB_OK | MB_ICONERROR);
			return 1;
		}
	}

	std::string error;
	if (!street_asset::loadStreetAssetFile(path, demo.asset, error)) {
		const std::string text = "Could not load the street asset:\n" + path + "\n\n" + error;
		MessageBoxA(nullptr, text.c_str(), "Street demo error", MB_OK | MB_ICONERROR);
		return 1;
	}
	if (!buildWorld(demo)) {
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
