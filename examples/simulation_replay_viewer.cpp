#include "simulation_replay_file.h"
#include "simulation_replay_playback.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <gl/GL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <string>

namespace {
using namespace simulation_replay;
constexpr UINT_PTR timerId = 1;
constexpr double pi = 3.14159265358979323846;

struct Viewer {
	Playback playback;
	HDC dc = nullptr;
	HGLRC context = nullptr;
	std::chrono::steady_clock::time_point previous = std::chrono::steady_clock::now();
	bool failed = false;
};

void releaseGraphics(HWND window, Viewer& viewer)
{
	if (viewer.context) { wglMakeCurrent(nullptr, nullptr); wglDeleteContext(viewer.context); viewer.context = nullptr; }
	if (viewer.dc) { ReleaseDC(window, viewer.dc); viewer.dc = nullptr; }
}

bool initializeGraphics(HWND window, Viewer& viewer)
{
	viewer.dc = GetDC(window);
	if (!viewer.dc) return false;
	PIXELFORMATDESCRIPTOR format{};
	format.nSize = sizeof(format); format.nVersion = 1;
	format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
	format.iPixelType = PFD_TYPE_RGBA; format.cColorBits = 24; format.cDepthBits = 24;
	format.iLayerType = PFD_MAIN_PLANE;
	const int index = ChoosePixelFormat(viewer.dc, &format);
	if (!index || !SetPixelFormat(viewer.dc, index, &format)) return false;
	viewer.context = wglCreateContext(viewer.dc);
	if (!viewer.context || !wglMakeCurrent(viewer.dc, viewer.context)) return false;
	glEnable(GL_DEPTH_TEST); glEnable(GL_NORMALIZE); glEnable(GL_LIGHTING); glEnable(GL_LIGHT0);
	glEnable(GL_COLOR_MATERIAL); glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
	glClearColor(0.72f, 0.84f, 0.95f, 1.0f);
	return true;
}

void drawSphere(float radius)
{
	for (int stack = 0; stack < 12; ++stack) {
		const double lower = -pi / 2.0 + pi * stack / 12;
		const double upper = -pi / 2.0 + pi * (stack + 1) / 12;
		glBegin(GL_TRIANGLE_STRIP);
		for (int slice = 0; slice <= 24; ++slice) {
			const double angle = 2.0 * pi * slice / 24;
			for (double latitude : {lower, upper}) {
				const float x = static_cast<float>(std::cos(latitude) * std::cos(angle));
				const float y = static_cast<float>(std::sin(latitude));
				const float z = static_cast<float>(std::cos(latitude) * std::sin(angle));
				glNormal3f(x, y, z); glVertex3f(radius * x, radius * y, radius * z);
			}
		}
		glEnd();
	}
}

const wchar_t* actionName(Action action)
{
	switch (action) {
	case Action::Add: return L"ADD";
	case Action::Remove: return L"REMOVE";
	case Action::Velocity: return L"VELOCITY";
	case Action::Step: return L"STEP";
	}
	return L"?";
}

void updateTitle(HWND window, const Viewer& viewer)
{
	const Event* event = viewer.playback.event();
	const Frame* frame = viewer.playback.frame();
	std::wstring title = L"Replay | event " + std::to_wstring(viewer.playback.position()) + L"/" +
		std::to_wstring(viewer.playback.count()) + L" | tick " + std::to_wstring(frame ? frame->tick : 0);
	if (event) {
		const bool success = event->action == Action::Add ? event->id != invalidBodyId : event->success;
		title += L" | "; title += actionName(event->action); title += success ? L" OK" : L" FAILED";
	}
	title += viewer.playback.paused() ? L" | paused" : L" | playing";
	title += L" | " + std::to_wstring(viewer.playback.speed()) + L"x | Space pause, Right step, R restart, +/- speed";
	SetWindowTextW(window, title.c_str());
}

bool render(HWND window, Viewer& viewer)
{
	if (!wglMakeCurrent(viewer.dc, viewer.context)) return false;
	RECT client{}; if (!GetClientRect(window, &client)) return false;
	const int width = (std::max)(1L, client.right - client.left);
	const int height = (std::max)(1L, client.bottom - client.top);
	glViewport(0, 0, width, height); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	glMatrixMode(GL_PROJECTION); glLoadIdentity();
	const double aspect = static_cast<double>(width) / height;
	glFrustum(-0.1 * aspect, 0.1 * aspect, -0.1, 0.1, 0.15, 100.0);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glTranslatef(0.0f, -1.0f, -19.0f);
	glRotatef(28.0f, 1.0f, 0.0f, 0.0f); glRotatef(-35.0f, 0.0f, 1.0f, 0.0f);
	const GLfloat light[] = {2.0f, 8.0f, 3.0f, 0.0f}; glLightfv(GL_LIGHT0, GL_POSITION, light);
	glColor3f(0.42f, 0.62f, 0.38f); glBegin(GL_QUADS); glNormal3f(0.0f, 1.0f, 0.0f);
	glVertex3f(-12.0f, 0.0f, -12.0f); glVertex3f(-12.0f, 0.0f, 12.0f);
	glVertex3f(12.0f, 0.0f, 12.0f); glVertex3f(12.0f, 0.0f, -12.0f); glEnd();
	if (const Frame* frame = viewer.playback.frame()) {
		for (const SphereSnapshot& snapshot : frame->bodies) {
			const auto& body = snapshot.body;
			if (body.isStatic) glColor3f(0.72f, 0.27f, 0.16f); else glColor3f(0.12f, 0.35f, 0.92f);
			glPushMatrix(); glTranslatef(body.position[0], body.position[1], body.position[2]);
			drawSphere(body.radius); glPopMatrix();
		}
	}
	return SwapBuffers(viewer.dc) != FALSE;
}

void fail(HWND window, Viewer& viewer, const wchar_t* message)
{
	viewer.failed = true;
	MessageBoxW(window, message, L"Replay viewer error", MB_OK | MB_ICONERROR);
	DestroyWindow(window);
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if (message == WM_NCCREATE) {
		const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
		SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
	}
	auto* viewer = reinterpret_cast<Viewer*>(GetWindowLongPtrW(window, GWLP_USERDATA));
	switch (message) {
	case WM_CREATE:
		if (!initializeGraphics(window, *viewer) || !SetTimer(window, timerId, 16, nullptr)) {
			releaseGraphics(window, *viewer); return -1;
		}
		viewer->previous = std::chrono::steady_clock::now(); updateTitle(window, *viewer); return 0;
	case WM_TIMER:
		if (wParam == timerId) {
			const auto now = std::chrono::steady_clock::now();
			viewer->playback.advance(std::chrono::duration<double>(now - viewer->previous).count());
			viewer->previous = now; updateTitle(window, *viewer); InvalidateRect(window, nullptr, FALSE);
		}
		return 0;
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) { DestroyWindow(window); return 0; }
		if ((lParam & (1LL << 30)) != 0) return 0;
		if (wParam == VK_SPACE) viewer->playback.setPaused(!viewer->playback.paused());
		else if (wParam == VK_RIGHT) { viewer->playback.setPaused(true); viewer->playback.step(); }
		else if (wParam == 'R') viewer->playback.restart();
		else if (wParam == VK_OEM_PLUS || wParam == VK_ADD)
			viewer->playback.setSpeed((std::min)(8.0, viewer->playback.speed() * 2.0));
		else if (wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT)
			viewer->playback.setSpeed((std::max)(0.25, viewer->playback.speed() / 2.0));
		viewer->previous = std::chrono::steady_clock::now(); updateTitle(window, *viewer); InvalidateRect(window, nullptr, FALSE); return 0;
	case WM_PAINT: {
		PAINTSTRUCT paint{}; BeginPaint(window, &paint);
		const bool ok = render(window, *viewer); EndPaint(window, &paint);
		if (!ok) fail(window, *viewer, L"Could not render the replay.");
		return 0;
	}
	case WM_DESTROY:
		KillTimer(window, timerId); releaseGraphics(window, *viewer); PostQuitMessage(viewer->failed ? 1 : 0); return 0;
	}
	return DefWindowProcW(window, message, wParam, lParam);
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (!argv || argc != 2) {
		if (argv) LocalFree(argv);
		MessageBoxW(nullptr, L"Usage: simulation_replay_viewer.exe <existing-replay-file>", L"Replay viewer", MB_OK | MB_ICONERROR);
		return 1;
	}
	const std::filesystem::path path(argv[1]); LocalFree(argv);
	Log log; std::string error; Viewer viewer;
	if (!readFile(path, log, error) || !viewer.playback.load(log)) {
		const std::wstring message = L"Could not load or validate replay: " + std::wstring(error.begin(), error.end());
		MessageBoxW(nullptr, message.c_str(), L"Replay viewer", MB_OK | MB_ICONERROR); return 1;
	}
	WNDCLASSW wc{}; wc.style = CS_OWNDC; wc.lpfnWndProc = windowProc; wc.hInstance = instance;
	wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); wc.lpszClassName = L"PhysicsReplayViewer";
	if (!RegisterClassW(&wc)) { MessageBoxW(nullptr, L"Could not register the replay window.", L"Replay viewer", MB_OK | MB_ICONERROR); return 1; }
	HWND window = CreateWindowExW(0, wc.lpszClassName, L"Replay", WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT, 1100, 720, nullptr, nullptr, instance, &viewer);
	if (!window) { MessageBoxW(nullptr, L"Could not create the window or initialize OpenGL.", L"Replay viewer", MB_OK | MB_ICONERROR); return 1; }
	ShowWindow(window, show); UpdateWindow(window);
	MSG message{}; int status = 0;
	while ((status = GetMessageW(&message, nullptr, 0, 0)) > 0) { TranslateMessage(&message); DispatchMessageW(&message); }
	return status < 0 ? 1 : static_cast<int>(message.wParam);
}
