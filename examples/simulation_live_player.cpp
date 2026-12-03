#include "simulation_player_policy.h"
#include "simulation_player_recording.h"
#include "simulation_player_obstacle.h"
#include "simulation_player_course.h"
#include "simulation_player_respawn.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <gl/GL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace {
using namespace physics::experimental;
constexpr UINT_PTR timerId = 1;
constexpr float fixedStep = 1.0f / 60.0f;
constexpr double pi = 3.14159265358979323846;

struct Demo {
	SimulationWorld world{4, fixedStep, {0.0f, -9.81f, 0.0f}, 4};
	simulation_player::Recording recording{world.configuration()};
	simulation_player::PlayerMapping player{&world, invalidBodyId};
	std::optional<simulation_player::Course> course;
	simulation_player::ObstacleSelection obstacles{{{
		{&world, {{0.0f, 0.8f, -2.0f}, {}, 0.8f, true}, invalidBodyId},
		{&world, {{3.0f, 1.0f, 0.0f}, {}, 1.0f, true}, invalidBodyId}
	}}};
	const wchar_t* feedback = L"ready";
	std::filesystem::path path;
	HDC dc = nullptr;
	HGLRC context = nullptr;
	std::chrono::steady_clock::time_point previous = std::chrono::steady_clock::now();
	double accumulator = 0.0;
	bool paused = false;
	bool full = false;
	bool failed = false;
};

bool add(Demo& demo, const SphereBody& body, BodyId& id)
{
	simulation_replay::Event event;
	event.action = simulation_replay::Action::Add;
	event.tick = demo.world.stepCount(); event.body = body;
	event.id = demo.world.addSphere(body); id = event.id;
	demo.recording.append(event, demo.world);
	return id != invalidBodyId && demo.recording.good();
}

void releaseGraphics(HWND window, Demo& demo)
{
	if (demo.context) { wglMakeCurrent(nullptr, nullptr); wglDeleteContext(demo.context); demo.context = nullptr; }
	if (demo.dc) { ReleaseDC(window, demo.dc); demo.dc = nullptr; }
}

bool initializeGraphics(HWND window, Demo& demo)
{
	demo.dc = GetDC(window);
	if (!demo.dc) return false;
	PIXELFORMATDESCRIPTOR format{};
	format.nSize = sizeof(format); format.nVersion = 1;
	format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	format.iPixelType = PFD_TYPE_RGBA; format.cColorBits = 24; format.cDepthBits = 24; format.iLayerType = PFD_MAIN_PLANE;
	const int index = ChoosePixelFormat(demo.dc, &format);
	if (!index || !SetPixelFormat(demo.dc, index, &format)) return false;
	demo.context = wglCreateContext(demo.dc);
	if (!demo.context || !wglMakeCurrent(demo.dc, demo.context)) return false;
	glEnable(GL_DEPTH_TEST); glClearColor(0.72f, 0.84f, 0.95f, 1.0f);
	return true;
}

bool render(HWND window, Demo& demo)
{
	if (!wglMakeCurrent(demo.dc, demo.context)) return false;
	RECT client{}; if (!GetClientRect(window, &client)) return false;
	const int width = (std::max)(1L, client.right - client.left), height = (std::max)(1L, client.bottom - client.top);
	glViewport(0, 0, width, height); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION); glLoadIdentity();
	const double aspect = static_cast<double>(width) / height;
	glOrtho(-10.0 * aspect, 10.0 * aspect, -10.0, 10.0, -20.0, 20.0);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity();
	glRotatef(-90.0f, 1.0f, 0.0f, 0.0f);
	glColor3f(0.42f, 0.62f, 0.38f); glBegin(GL_QUADS);
	glVertex3f(-20, 0, -20); glVertex3f(-20, 0, 20); glVertex3f(20, 0, 20); glVertex3f(20, 0, -20); glEnd();
	glColor3f(0.25f, 0.4f, 0.25f); glBegin(GL_LINES);
	for (int i = -20; i <= 20; ++i) {
		glVertex3f(static_cast<float>(i), 0.01f, -20); glVertex3f(static_cast<float>(i), 0.01f, 20);
		glVertex3f(-20, 0.01f, static_cast<float>(i)); glVertex3f(20, 0.01f, static_cast<float>(i));
	}
	glEnd();
	for (std::size_t i = 0; i < simulation_player::courseRegions.size(); ++i) {
		const auto& region = simulation_player::courseRegions[i];
		if (i < demo.course->progress()) glColor3f(0.1f, 0.8f, 0.2f);
		else if (i == demo.course->progress()) glColor3f(0.0f, 0.75f, 0.95f);
		else glColor3f(0.45f, 0.45f, 0.45f);
		glBegin(GL_TRIANGLE_FAN);
		glVertex3f(region.x, 0.02f, region.z);
		for (int j = 0; j <= 48; ++j) {
			const double angle = 2.0 * pi * j / 48;
			glVertex3f(region.x + region.radius * static_cast<float>(std::cos(angle)), 0.02f,
				region.z + region.radius * static_cast<float>(std::sin(angle)));
		}
		glEnd();
	}
	SphereSnapshot bodies[4]{}; std::size_t count = 0;
	if (!demo.world.copySpheres(bodies, 4, count) || count > 4) return false;
	for (std::size_t i = 0; i < count; ++i) {
		const auto& b = bodies[i].body;
		if (bodies[i].id == demo.player.id) glColor3f(0.12f, 0.35f, 0.92f); else glColor3f(0.72f, 0.27f, 0.16f);
		glBegin(GL_TRIANGLE_FAN); glVertex3f(b.position[0], b.position[1] + b.radius, b.position[2]);
		for (int j = 0; j <= 32; ++j) {
			const double angle = 2.0 * pi * j / 32;
			glVertex3f(b.position[0] + b.radius * static_cast<float>(std::cos(angle)), b.position[1],
				b.position[2] + b.radius * static_cast<float>(std::sin(angle)));
		}
		glEnd();
	}
	const auto& selected = demo.obstacles.selected().authored;
	glColor3f(1.0f, 0.9f, 0.0f);
	glLineWidth(3.0f);
	glBegin(GL_LINE_LOOP);
	for (int j = 0; j < 48; ++j) {
		const double angle = 2.0 * pi * j / 48;
		glVertex3f(selected.position[0] + (selected.radius + 0.25f) * static_cast<float>(std::cos(angle)), 3.0f,
			selected.position[2] + (selected.radius + 0.25f) * static_cast<float>(std::sin(angle)));
	}
	glEnd();
	glLineWidth(1.0f);
	return SwapBuffers(demo.dc) != FALSE;
}

void title(HWND window, const Demo& demo)
{
	std::wstring text = L"Player demo | obstacle " + std::to_wstring(demo.obstacles.selectedIndex() + 1);
	text += demo.obstacles.selected().id == invalidBodyId ? L" absent | " : L" present | ";
	text += demo.full ? L"recording full" : (demo.paused ? L"paused" : L"running");
	text += demo.course->completed() ? L" | COURSE COMPLETE" : L" | next cyan region";
	text += L" (" + std::to_wstring(demo.course->progress()) + L"/3)";
	text += L" | "; text += demo.feedback;
	text += L" | 1/2 select, O toggle, P pause, R reset, T respawn, WASD, Esc";
	SetWindowTextW(window, text.c_str());
}

bool update(HWND window, Demo& demo)
{
	const auto now = std::chrono::steady_clock::now();
	const double elapsed = std::clamp(std::chrono::duration<double>(now - demo.previous).count(), 0.0, 0.1);
	demo.previous = now;
	if (demo.paused || demo.full || demo.course->completed()) { demo.accumulator = 0.0; return true; }
	demo.accumulator += elapsed;
	unsigned int steps = 0;
	while (demo.accumulator >= fixedStep && steps < 8) {
		if (!demo.recording.room(2)) { demo.full = true; demo.accumulator = 0; title(window, demo); break; }
		const bool focused = GetFocus() == window;
		const int x = static_cast<int>(focused && (GetKeyState('D') & 0x8000)) - static_cast<int>(focused && (GetKeyState('A') & 0x8000));
		const int z = static_cast<int>(focused && (GetKeyState('S') & 0x8000)) - static_cast<int>(focused && (GetKeyState('W') & 0x8000));
		const auto before = demo.course->progress();
		const auto result = demo.course->tick(demo.world, x, z, false,
			&simulation_player::Recording::observe, &demo.recording);
		if (!demo.recording.good()) return false;
		if (result.result != simulation_player::Result::Stepped) {
			demo.paused = true; demo.accumulator = 0; title(window, demo);
			MessageBoxW(window, L"A movement command or step failed. The demo is paused; P retries with current input.", L"Player demo", MB_OK | MB_ICONWARNING);
			break;
		}
		demo.accumulator -= fixedStep; ++steps;
		if (demo.course->progress() != before) title(window, demo);
		if (demo.course->completed()) { demo.accumulator = 0.0; break; }
	}
	if (demo.accumulator >= fixedStep) demo.accumulator = std::fmod(demo.accumulator, fixedStep);
	InvalidateRect(window, nullptr, FALSE);
	return true;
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
		if (!initializeGraphics(window, *demo) || !SetTimer(window, timerId, 16, nullptr)) { releaseGraphics(window, *demo); return -1; }
		demo->previous = std::chrono::steady_clock::now(); return 0;
	case WM_TIMER:
		try {
			if (wParam != timerId || update(window, *demo)) return 0;
		} catch (const std::exception&) {}
		demo->failed = true; MessageBoxW(window, L"Update or recording failed; closing.", L"Player demo", MB_OK | MB_ICONERROR); DestroyWindow(window); return 0;
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) DestroyWindow(window);
		else if (wParam == 'T' && !(lParam & (static_cast<LPARAM>(1) << 30)) && !demo->full) {
			try {
				const auto result = simulation_player::respawn(demo->world, demo->player, *demo->course, demo->recording);
				if (!demo->recording.good() || result == simulation_player::RespawnResult::RollbackFailed)
					throw std::runtime_error("respawn recording or rollback failed");
				switch (result) {
				case simulation_player::RespawnResult::Respawned: demo->feedback = L"respawned; course reset"; demo->accumulator = 0; demo->previous = std::chrono::steady_clock::now(); break;
				case simulation_player::RespawnResult::Blocked: demo->feedback = L"respawn blocked"; break;
				case simulation_player::RespawnResult::Stale: demo->feedback = L"respawn stale player"; break;
				case simulation_player::RespawnResult::WrongWorld: demo->feedback = L"respawn wrong world"; break;
				case simulation_player::RespawnResult::RecordingFull: demo->feedback = L"respawn recording full"; break;
				case simulation_player::RespawnResult::AddFailed: demo->feedback = L"respawn add failed"; break;
				case simulation_player::RespawnResult::RemoveFailed: demo->feedback = L"respawn rolled back"; break;
				case simulation_player::RespawnResult::RollbackFailed: break;
				}
				title(window, *demo); InvalidateRect(window, nullptr, FALSE);
			} catch (const std::exception&) {
				demo->failed = true; MessageBoxW(window, L"Respawn failed unexpectedly; closing.", L"Player demo", MB_OK | MB_ICONERROR); DestroyWindow(window);
			}
		}
		else if (wParam == 'R' && !(lParam & (static_cast<LPARAM>(1) << 30)) && !demo->full) {
			demo->course->reset(); demo->accumulator = 0; demo->previous = std::chrono::steady_clock::now();
			demo->feedback = L"course reset"; title(window, *demo); InvalidateRect(window, nullptr, FALSE);
		}
		else if ((wParam == '1' || wParam == '2') && !(lParam & (static_cast<LPARAM>(1) << 30))) {
			demo->obstacles.select(static_cast<std::size_t>(wParam - '1'));
			demo->feedback = L"selected"; title(window, *demo); InvalidateRect(window, nullptr, FALSE);
		}
		else if (wParam == 'P' && !(lParam & (static_cast<LPARAM>(1) << 30)) && !demo->full) {
			demo->paused = !demo->paused; demo->accumulator = 0; demo->previous = std::chrono::steady_clock::now(); title(window, *demo);
		}
		else if (wParam == 'O' && !(lParam & (static_cast<LPARAM>(1) << 30)) && !demo->full) {
			try {
				const auto result = demo->obstacles.toggle(demo->world, demo->recording);
				if (!demo->recording.good()) throw std::runtime_error("recording failed");
				switch (result) {
				case simulation_player::ObstacleResult::Removed: demo->feedback = L"removed"; break;
				case simulation_player::ObstacleResult::Restored: demo->feedback = L"restored"; break;
				case simulation_player::ObstacleResult::Blocked: demo->feedback = L"blocked: move clear"; break;
				case simulation_player::ObstacleResult::Stale: demo->feedback = L"stale mapping"; break;
				case simulation_player::ObstacleResult::WrongWorld: demo->feedback = L"wrong world"; break;
				case simulation_player::ObstacleResult::RecordingFull: demo->feedback = L"recording full"; demo->full = true; break;
				case simulation_player::ObstacleResult::CommandFailed: demo->feedback = L"world command failed"; break;
				}
				title(window, *demo);
				InvalidateRect(window, nullptr, FALSE);
			} catch (const std::exception&) {
				demo->failed = true; MessageBoxW(window, L"Obstacle recording failed; closing.", L"Player demo", MB_OK | MB_ICONERROR); DestroyWindow(window);
			}
		}
		return 0;
	case WM_ERASEBKGND: return 1;
	case WM_PAINT: {
		PAINTSTRUCT paint{}; BeginPaint(window, &paint); const bool ok = render(window, *demo); EndPaint(window, &paint);
		if (!ok) { demo->failed = true; DestroyWindow(window); } return 0;
	}
	case WM_DESTROY: KillTimer(window, timerId); releaseGraphics(window, *demo); PostQuitMessage(0); return 0;
	default: return DefWindowProcW(window, message, wParam, lParam);
	}
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
	try {
		int argc = 0; wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
		if (!argv) return 1;
		if (argc > 2) { LocalFree(argv); MessageBoxW(nullptr, L"Usage: simulation_live_player [new replay path]", L"Player demo", MB_OK); return 1; }
		Demo demo; if (argc == 2) demo.path = argv[1]; LocalFree(argv);
		if (!add(demo, simulation_player::playerSpawn, demo.player.id) ||
			!add(demo, demo.obstacles.at(0).authored, demo.obstacles.at(0).id) ||
			!add(demo, demo.obstacles.at(1).authored, demo.obstacles.at(1).id)) return 1;
		demo.course.emplace(demo.world, demo.player.id);
		WNDCLASSW wc{}; wc.style = CS_OWNDC; wc.lpfnWndProc = windowProc; wc.hInstance = instance;
		wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); wc.lpszClassName = L"PhysicsEngineCoreLivePlayer";
		if (!RegisterClassW(&wc)) return 1;
		HWND window = CreateWindowExW(0, wc.lpszClassName, L"Player demo",
			WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1000, 700, nullptr, nullptr, instance, &demo);
		if (!window) return 1;
		title(window, demo); ShowWindow(window, showCommand); UpdateWindow(window);
		MSG message{}; int result;
		while ((result = GetMessageW(&message, nullptr, 0, 0)) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
		if (result == -1 || demo.failed) return 1;
		if (!demo.path.empty()) {
			std::string error;
			if (!demo.recording.save(demo.path, error)) {
				MessageBoxA(nullptr, error.c_str(), "Replay save or verification failed", MB_OK | MB_ICONERROR); return 1;
			}
			MessageBoxW(nullptr, L"Replay saved and verified.", L"Player demo", MB_OK);
		}
		return 0;
	} catch (const std::exception&) {
		MessageBoxW(nullptr, L"The demo encountered an error.", L"Player demo", MB_OK | MB_ICONERROR); return 1;
	}
}
