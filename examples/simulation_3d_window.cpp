#include "experimental/SimulationWorld.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <gl/GL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <initializer_list>

namespace {

using namespace physics::experimental;
constexpr float fixedStep = 1.0f / 60.0f;
constexpr UINT_PTR timerId = 1;
constexpr double pi = 3.14159265358979323846;

struct Demo {
	SimulationWorld world{5, fixedStep, {0.0f, -9.81f, 0.0f}, 4};
	BodyId player = invalidBodyId;
	HDC dc = nullptr;
	HGLRC context = nullptr;
	std::chrono::steady_clock::time_point previous = std::chrono::steady_clock::now();
	double accumulator = 0.0;
	bool failed = false;
};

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
	glEnable(GL_LIGHTING);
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

bool render(HWND window, Demo& demo)
{
	if (!wglMakeCurrent(demo.dc, demo.context)) return false;
	RECT client{};
	if (!GetClientRect(window, &client)) return false;
	const int width = (std::max)(1L, client.right - client.left);
	const int height = (std::max)(1L, client.bottom - client.top);
	glViewport(0, 0, width, height);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	const double aspect = static_cast<double>(width) / height;
	glFrustum(-0.1 * aspect, 0.1 * aspect, -0.1, 0.1, 0.15, 100.0);
	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
	glTranslatef(0.0f, -1.0f, -19.0f);
	glRotatef(28.0f, 1.0f, 0.0f, 0.0f);
	glRotatef(-35.0f, 0.0f, 1.0f, 0.0f);
	const GLfloat light[] = {2.0f, 8.0f, 3.0f, 0.0f};
	glLightfv(GL_LIGHT0, GL_POSITION, light);

	glColor3f(0.42f, 0.62f, 0.38f);
	glBegin(GL_QUADS);
	glNormal3f(0.0f, 1.0f, 0.0f);
	glVertex3f(-12.0f, 0.0f, -12.0f);
	glVertex3f(-12.0f, 0.0f, 12.0f);
	glVertex3f(12.0f, 0.0f, 12.0f);
	glVertex3f(12.0f, 0.0f, -12.0f);
	glEnd();
	glDisable(GL_LIGHTING);
	glColor3f(0.24f, 0.39f, 0.23f);
	glBegin(GL_LINES);
	for (int i = -12; i <= 12; ++i) {
		glVertex3f(static_cast<float>(i), 0.01f, -12.0f);
		glVertex3f(static_cast<float>(i), 0.01f, 12.0f);
		glVertex3f(-12.0f, 0.01f, static_cast<float>(i));
		glVertex3f(12.0f, 0.01f, static_cast<float>(i));
	}
	glEnd();
	glEnable(GL_LIGHTING);

	SphereSnapshot bodies[5]{};
	std::size_t count = 0;
	if (!demo.world.copySpheres(bodies, 5, count) || count > 5) return false;
	for (std::size_t i = 0; i < count; ++i) {
		const SphereBody& body = bodies[i].body;
		if (bodies[i].id == demo.player) glColor3f(0.12f, 0.35f, 0.92f);
		else if (body.isStatic) glColor3f(0.72f, 0.27f, 0.16f);
		else glColor3f(0.9f, 0.72f, 0.1f);
		glPushMatrix();
		glTranslatef(body.position[0], body.position[1], body.position[2]);
		drawSphere(body.radius);
		glPopMatrix();
	}
	return SwapBuffers(demo.dc) != FALSE;
}

bool update(HWND window, Demo& demo)
{
	const auto now = std::chrono::steady_clock::now();
	demo.accumulator += std::clamp(std::chrono::duration<double>(now - demo.previous).count(), 0.0, 0.1);
	demo.previous = now;
	const double step = demo.world.configuration().fixedStepSeconds;
	unsigned int steps = 0;
	while (demo.accumulator >= step && steps < 8) {
		SphereBody player{};
		if (!demo.world.getSphere(demo.player, player)) return false;
		const bool focused = GetFocus() == window;
		const bool left = focused && (GetKeyState('A') & 0x8000) != 0;
		const bool right = focused && (GetKeyState('D') & 0x8000) != 0;
		const bool forward = focused && (GetKeyState('W') & 0x8000) != 0;
		const bool backward = focused && (GetKeyState('S') & 0x8000) != 0;
		float x = static_cast<float>(right) - static_cast<float>(left);
		float z = static_cast<float>(backward) - static_cast<float>(forward);
		const float length = std::sqrt(x * x + z * z);
		if (length > 0.0f) { x /= length; z /= length; }
		player.velocity[0] = 3.0f * x;
		player.velocity[2] = 3.0f * z;
		if (!demo.world.setSphereVelocity(demo.player, player.velocity) || !demo.world.step()) return false;
		demo.accumulator -= step;
		++steps;
	}
	if (demo.accumulator >= step) demo.accumulator = std::fmod(demo.accumulator, step);
	InvalidateRect(window, nullptr, FALSE);
	return true;
}

void fail(HWND window, Demo& demo)
{
	demo.failed = true;
	KillTimer(window, timerId);
	MessageBoxW(window, L"The demo could not update or render and will close.", L"Simulation error", MB_OK | MB_ICONERROR);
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
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) DestroyWindow(window);
		else if (wParam == VK_SPACE && (lParam & (static_cast<LPARAM>(1) << 30)) == 0) {
			SphereBody body{};
			if (!demo->world.getSphere(demo->player, body)) fail(window, *demo);
			else if (body.position[1] <= body.radius + 0.001f && body.velocity[1] <= 0.0f &&
				!demo->world.applySphereImpulse(demo->player, {0.0f, 4.5f, 0.0f})) fail(window, *demo);
		}
		return 0;
	case WM_ERASEBKGND: return 1;
	case WM_PAINT: {
		PAINTSTRUCT paint{};
		BeginPaint(window, &paint);
		const bool ok = render(window, *demo);
		EndPaint(window, &paint);
		if (!ok) fail(window, *demo);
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

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
	Demo demo;
	demo.player = demo.world.addSphere({{0.0f, 0.5f, 2.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId obstacle1 = demo.world.addSphere({{0.0f, 0.8f, -2.0f}, {0.0f, 0.0f, 0.0f}, 0.8f, true});
	const BodyId obstacle2 = demo.world.addSphere({{3.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f, true});
	const BodyId ball = demo.world.addSphere({{-2.0f, 3.0f, -1.0f}, {0.0f, 0.0f, 0.0f}, 0.6f});
	if (demo.player == invalidBodyId || obstacle1 == invalidBodyId || obstacle2 == invalidBodyId || ball == invalidBodyId) return 1;
	WNDCLASSW windowClass{};
	windowClass.style = CS_OWNDC;
	windowClass.lpfnWndProc = windowProc;
	windowClass.hInstance = instance;
	windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
	windowClass.lpszClassName = L"PhysicsEngineCorePhase17ThreeDimensionalDemo";
	if (!RegisterClassW(&windowClass)) return 1;
	HWND window = CreateWindowExW(0, windowClass.lpszClassName,
		L"PhysicsEngineCore 3D demo - WASD move, Space jump, Esc quit",
		WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1000, 700, nullptr, nullptr, instance, &demo);
	if (!window) {
		MessageBoxW(nullptr, L"Unable to create the OpenGL demo window.", L"Simulation error", MB_OK | MB_ICONERROR);
		return 1;
	}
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
