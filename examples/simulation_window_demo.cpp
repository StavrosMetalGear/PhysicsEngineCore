#include "experimental/SimulationWorld.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {

using namespace physics::experimental;
constexpr float fixedStep = 1.0f / 60.0f;
constexpr UINT_PTR timerId = 1;

struct Demo {
	SimulationWorld world{4, fixedStep, {0.0f, -9.81f, 0.0f}, 4};
	BodyId player = invalidBodyId;
	std::chrono::steady_clock::time_point previous = std::chrono::steady_clock::now();
	double accumulator = 0.0;
	bool failed = false;
};

void fail(HWND window, Demo& demo)
{
	demo.failed = true;
	KillTimer(window, timerId);
	MessageBoxW(window, L"The physics simulation failed. The demo will close.", L"Simulation error", MB_OK | MB_ICONERROR);
	DestroyWindow(window);
}

bool update(HWND window, Demo& demo)
{
	const auto now = std::chrono::steady_clock::now();
	const double elapsed = std::chrono::duration<double>(now - demo.previous).count();
	demo.previous = now;
	demo.accumulator += std::clamp(elapsed, 0.0, 0.1);
	const double step = static_cast<double>(fixedStep);
	unsigned int steps = 0;
	while (demo.accumulator >= step && steps < 8) {
		SphereBody player{};
		if (!demo.world.getSphere(demo.player, player)) return false;
		const bool focused = GetFocus() == window;
		const bool left = focused && (GetKeyState(VK_LEFT) & 0x8000) != 0;
		const bool right = focused && (GetKeyState(VK_RIGHT) & 0x8000) != 0;
		player.velocity[0] = 3.0f * (static_cast<float>(right) - static_cast<float>(left));
		if (!demo.world.setSphereVelocity(demo.player, player.velocity) || !demo.world.step()) return false;
		demo.accumulator -= step;
		++steps;
	}
	if (demo.accumulator >= step) demo.accumulator = std::fmod(demo.accumulator, step);
	InvalidateRect(window, nullptr, FALSE);
	return true;
}

void paint(HWND window, Demo& demo)
{
	PAINTSTRUCT paintInfo{};
	HDC dc = BeginPaint(window, &paintInfo);
	RECT client{};
	GetClientRect(window, &client);
	FillRect(dc, &client, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
	SetBkMode(dc, TRANSPARENT);
	constexpr wchar_t instructions[] = L"Left/Right: move   Space: jump   Esc: quit";
	TextOutW(dc, 12, 12, instructions, static_cast<int>(sizeof(instructions) / sizeof(instructions[0]) - 1));

	const int floorY = client.bottom - 50;
	MoveToEx(dc, 0, floorY, nullptr);
	LineTo(dc, client.right, floorY);
	SphereSnapshot bodies[4]{};
	std::size_t count = 0;
	if (demo.world.copySpheres(bodies, 4, count) && count <= 4) {
		for (std::size_t i = 0; i < count; ++i) {
			const SphereBody& body = bodies[i].body;
			const double x = static_cast<double>(client.right) / 2.0 + static_cast<double>(body.position[0]) * 50.0;
			const double y = static_cast<double>(floorY) - static_cast<double>(body.position[1]) * 50.0;
			const double radius = static_cast<double>(body.radius) * 50.0;
			if (x + radius < 0 || x - radius > client.right || y + radius < 0 || y - radius > client.bottom) continue;
			HBRUSH brush = CreateSolidBrush(body.isStatic ? RGB(170, 80, 60) : RGB(40, 120, 210));
			if (!brush) continue;
			HGDIOBJ oldBrush = SelectObject(dc, brush);
			Ellipse(dc, static_cast<int>(x - radius), static_cast<int>(y - radius),
				static_cast<int>(x + radius), static_cast<int>(y + radius));
			SelectObject(dc, oldBrush);
			DeleteObject(brush);
		}
	}
	EndPaint(window, &paintInfo);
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
		if (!SetTimer(window, timerId, 16, nullptr)) return -1;
		demo->previous = std::chrono::steady_clock::now();
		return 0;
	case WM_TIMER:
		if (wParam == timerId && !update(window, *demo)) fail(window, *demo);
		return 0;
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) {
			DestroyWindow(window);
		} else if (wParam == VK_SPACE && (lParam & (static_cast<LPARAM>(1) << 30)) == 0) {
			SphereBody body{};
			if (!demo->world.getSphere(demo->player, body)) {
				fail(window, *demo);
			} else if (body.position[1] <= body.radius + 0.001f && body.velocity[1] <= 0.0f &&
				!demo->world.applySphereImpulse(demo->player, {0.0f, 4.5f, 0.0f})) {
				fail(window, *demo);
			}
		}
		return 0;
	case WM_PAINT:
		paint(window, *demo);
		return 0;
	case WM_DESTROY:
		KillTimer(window, timerId);
		PostQuitMessage(0);
		return 0;
	default:
		return DefWindowProcW(window, message, wParam, lParam);
	}
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
	Demo demo;
	demo.player = demo.world.addSphere({{0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.5f});
	const BodyId left = demo.world.addSphere({{-3.0f, 0.75f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.75f, true});
	const BodyId right = demo.world.addSphere({{3.0f, 0.75f, 0.0f}, {0.0f, 0.0f, 0.0f}, 0.75f, true});
	if (demo.player == invalidBodyId || left == invalidBodyId || right == invalidBodyId) return 1;

	WNDCLASSW windowClass{};
	windowClass.lpfnWndProc = windowProc;
	windowClass.hInstance = instance;
	windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
	windowClass.lpszClassName = L"PhysicsEngineCorePhase17Demo";
	if (!RegisterClassW(&windowClass)) return 1;
	HWND window = CreateWindowExW(0, windowClass.lpszClassName, L"PhysicsEngineCore - experimental demo",
		WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 800, 500, nullptr, nullptr, instance, &demo);
	if (!window) return 1;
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
