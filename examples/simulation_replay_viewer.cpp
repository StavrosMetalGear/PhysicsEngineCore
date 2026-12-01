#include "simulation_replay_file.h"
#include "simulation_replay_playback.h"
#include "simulation_replay_camera.h"
#include "simulation_replay_selection.h"
#include "simulation_replay_inspection.h"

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
#include <exception>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>

namespace {
using namespace simulation_replay;
constexpr UINT_PTR timerId = 1;
constexpr double pi = 3.14159265358979323846;

struct Viewer {
	Playback playback;
	ReplayCamera camera;
	ReplaySelection selection;
	HDC dc = nullptr;
	HGLRC context = nullptr;
	GLuint font = 0;
	std::chrono::steady_clock::time_point previous = std::chrono::steady_clock::now();
	bool failed = false;
};

void releaseGraphics(HWND window, Viewer& viewer)
{
	if (viewer.font && viewer.context && wglMakeCurrent(viewer.dc, viewer.context)) glDeleteLists(viewer.font, 96);
	viewer.font = 0;
	if (viewer.context) { wglMakeCurrent(nullptr, nullptr); wglDeleteContext(viewer.context); viewer.context = nullptr; }
	if (viewer.dc) { ReleaseDC(window, viewer.dc); viewer.dc = nullptr; }
}

std::string bodyText(const SphereSnapshot* snapshot)
{
	if (!snapshot) return "No body selected (Tab / Shift+Tab)";
	const auto& body = snapshot->body;
	std::ostringstream out; out.imbue(std::locale::classic()); out << std::setprecision(6);
	out << "ID " << snapshot->id << (body.isStatic ? " static" : " dynamic")
		<< "  pos (" << body.position[0] << ", " << body.position[1] << ", " << body.position[2] << ')';
	return out.str();
}

std::string bodyDetails(const SphereSnapshot* snapshot)
{
	if (!snapshot) return "";
	const auto& body = snapshot->body;
	std::ostringstream out; out.imbue(std::locale::classic()); out << std::setprecision(6);
	out << "vel (" << body.velocity[0] << ", " << body.velocity[1] << ", " << body.velocity[2]
		<< ")  radius " << body.radius << "  mass " << body.mass;
	return out.str();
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
	viewer.font = glGenLists(96);
	if (!viewer.font) return false;
	HFONT font = CreateFontW(-20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, ANSI_CHARSET,
		OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Arial");
	if (!font) return false;
	HGDIOBJ oldFont = SelectObject(viewer.dc, font);
	if (!oldFont || oldFont == HGDI_ERROR) { DeleteObject(font); return false; }
	const bool fontReady = wglUseFontBitmapsW(viewer.dc, 32, 96, viewer.font) != FALSE;
	SelectObject(viewer.dc, oldFont); DeleteObject(font);
	if (!fontReady) return false;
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
	case Action::Guard: return L"GUARD";
	}
	return L"?";
}

std::string statusText(const Viewer& viewer)
{
	const Event* event = viewer.playback.event();
	const Frame* frame = viewer.playback.frame();
	std::string title = "Event " + std::to_string(viewer.playback.position()) + "/" +
		std::to_string(viewer.playback.count()) + " | Tick " + std::to_string(frame ? frame->tick : 0);
	if (event) {
		const bool success = event->action == Action::Guard ? event->guardOutcome == GuardOutcome::Stepped :
			(event->action == Action::Add ? event->id != invalidBodyId : event->success);
		const wchar_t* name = actionName(event->action);
		title += " | "; while (*name) title += static_cast<char>(*name++);
		if (event->action == Action::Guard && event->guardOutcome == GuardOutcome::Paused) title += " PAUSED";
		else if (event->action == Action::Guard && event->guardOutcome == GuardOutcome::StepFailed) title += " STEP FAILED";
		else title += success ? " OK" : " FAILED";
	}
	else title += " | BEFORE FIRST EVENT";
	title += viewer.playback.paused() ? " | PAUSED" : " | PLAYING";
	title += " | " + std::to_string(viewer.playback.speed()) + "x";
	return title;
}

void updateTitle(HWND window, const Viewer& viewer)
{
	const std::string text = statusText(viewer);
	const std::wstring title = L"Replay | " + std::wstring(text.begin(), text.end());
	SetWindowTextW(window, title.c_str());
}

void drawText(const Viewer& viewer, int x, int y, const std::string& text)
{
	glRasterPos2i(x, y); glListBase(viewer.font - 32);
	glCallLists(static_cast<GLsizei>(text.size()), GL_UNSIGNED_BYTE, text.data());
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
	const double distance = viewer.camera.distance();
	const double nearPlane = distance * 0.0001, farPlane = distance * 10000.0;
	glFrustum(-nearPlane * (2.0 / 3.0) * aspect, nearPlane * (2.0 / 3.0) * aspect,
		-nearPlane * (2.0 / 3.0), nearPlane * (2.0 / 3.0), nearPlane, farPlane);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity(); glTranslated(0.0, 0.0, -distance);
	glRotated(viewer.camera.pitch(), 1.0, 0.0, 0.0); glRotated(viewer.camera.yaw(), 0.0, 1.0, 0.0);
	const auto& center = viewer.camera.center();
	const GLfloat light[] = {2.0f, 8.0f, 3.0f, 0.0f}; glLightfv(GL_LIGHT0, GL_POSITION, light);
	glPushMatrix(); glTranslated(-center[0], -center[1], -center[2]);
	glColor3f(0.42f, 0.62f, 0.38f); glBegin(GL_QUADS); glNormal3f(0.0f, 1.0f, 0.0f);
	glVertex3f(-12.0f, 0.0f, -12.0f); glVertex3f(-12.0f, 0.0f, 12.0f);
	glVertex3f(12.0f, 0.0f, 12.0f); glVertex3f(12.0f, 0.0f, -12.0f); glEnd(); glPopMatrix();
	if (const Frame* frame = viewer.playback.frame()) {
		for (const SphereSnapshot& snapshot : frame->bodies) {
			const auto& body = snapshot.body;
			if (snapshot.id == viewer.selection.id()) glColor3f(1.0f, 0.85f, 0.05f);
			else if (body.isStatic) glColor3f(0.72f, 0.27f, 0.16f); else glColor3f(0.12f, 0.35f, 0.92f);
			glPushMatrix(); glTranslated(static_cast<double>(body.position[0]) - center[0],
				static_cast<double>(body.position[1]) - center[1], static_cast<double>(body.position[2]) - center[2]);
			drawSphere(body.radius); glPopMatrix();
		}
	}
	glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING);
	glMatrixMode(GL_PROJECTION); glLoadIdentity(); glOrtho(0, width, 0, height, -1, 1);
	glMatrixMode(GL_MODELVIEW); glLoadIdentity();
	glColor3f(0.08f, 0.08f, 0.08f); glBegin(GL_QUADS);
	glVertex2i(0, height); glVertex2i(width, height); glVertex2i(width, height - 183); glVertex2i(0, height - 183); glEnd();
	const Event* event = viewer.playback.event();
	const bool failed = event && (event->action == Action::Guard ? event->guardOutcome != GuardOutcome::Stepped :
		(event->action == Action::Add ? event->id == invalidBodyId : !event->success));
	if (failed) glColor3f(1.0f, 0.4f, 0.35f); else glColor3f(1.0f, 1.0f, 1.0f);
	drawText(viewer, 10, height - 23, statusText(viewer));
	glColor3f(1.0f, 1.0f, 1.0f);
	drawText(viewer, 10, height - 48, "Blue: dynamic  Brown: static  Yellow: selected  H: controls");
	const SphereSnapshot* selected = viewer.selection.selected(viewer.playback.frame());
	drawText(viewer, 10, height - 73, bodyText(selected));
	drawText(viewer, 10, height - 98, bodyDetails(selected));
	GuardDetails guardDetails;
	if (inspectGuard(event, guardDetails)) {
		drawText(viewer, 10, height - 123, guardDetails.outcome + " | " + guardDetails.chunkIds);
		drawText(viewer, 10, height - 148, guardDetails.interval);
		drawText(viewer, 10, height - 173, guardDetails.displacement);
	}
	glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING);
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
			viewer->selection.reconcile(viewer->playback.frame());
			viewer->previous = now; updateTitle(window, *viewer); InvalidateRect(window, nullptr, FALSE);
		}
		return 0;
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) { DestroyWindow(window); return 0; }
		if ((lParam & (1LL << 30)) != 0 && wParam != 'W' && wParam != 'A' && wParam != 'S' && wParam != 'D' &&
			wParam != 'Q' && wParam != 'E' && wParam != 'I' && wParam != 'J' && wParam != 'K' && wParam != 'L') return 0;
		if (wParam == VK_SPACE) viewer->playback.setPaused(!viewer->playback.paused());
		else if (wParam == VK_RIGHT) { viewer->playback.setPaused(true); viewer->playback.step(); }
		else if (wParam == 'R') viewer->playback.restart();
		else if (wParam == VK_TAB) viewer->selection.next(viewer->playback.frame(), (GetKeyState(VK_SHIFT) & 0x8000) != 0);
		else if (wParam == 'F') {
			RECT client{};
			if (GetClientRect(window, &client) && client.right > client.left && client.bottom > client.top)
				viewer->camera.frame(viewer->playback.frame(), static_cast<double>(client.right - client.left) / (client.bottom - client.top));
		}
		else if (wParam == 'J') viewer->camera.orbit(-5.0, 0.0);
		else if (wParam == 'L') viewer->camera.orbit(5.0, 0.0);
		else if (wParam == 'I') viewer->camera.orbit(0.0, -5.0);
		else if (wParam == 'K') viewer->camera.orbit(0.0, 5.0);
		else if (wParam == 'A') viewer->camera.pan(-0.05, 0.0);
		else if (wParam == 'D') viewer->camera.pan(0.05, 0.0);
		else if (wParam == 'W') viewer->camera.pan(0.0, 0.05);
		else if (wParam == 'S') viewer->camera.pan(0.0, -0.05);
		else if (wParam == 'Q') viewer->camera.zoom(0.8);
		else if (wParam == 'E') viewer->camera.zoom(1.25);
		else if (wParam == 'H') MessageBoxW(window,
			L"Space: pause/resume   Right: step   R: restart\nTab / Shift+Tab: select body   +/-: playback speed\nF: frame   I/J/K/L: orbit   W/A/S/D: pan   Q/E: zoom   Esc: quit\nBlue = dynamic; brown = static; yellow = selected. Failed commands pause playback.",
			L"Replay viewer controls", MB_OK | MB_ICONINFORMATION);
		else if (wParam == VK_OEM_PLUS || wParam == VK_ADD)
			viewer->playback.setSpeed((std::min)(8.0, viewer->playback.speed() * 2.0));
		else if (wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT)
			viewer->playback.setSpeed((std::max)(0.25, viewer->playback.speed() / 2.0));
		if (wParam == VK_SPACE || wParam == VK_RIGHT || wParam == 'R' || wParam == 'H' ||
			wParam == VK_OEM_PLUS || wParam == VK_ADD || wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT)
			viewer->previous = std::chrono::steady_clock::now();
		viewer->selection.reconcile(viewer->playback.frame());
		updateTitle(window, *viewer); InvalidateRect(window, nullptr, FALSE); return 0;
	case WM_ERASEBKGND: return 1;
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

int runViewer(HINSTANCE instance, int show)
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
	if (!readFile(path, log, error)) {
		const std::wstring message = L"Could not load or validate replay: " + std::wstring(error.begin(), error.end());
		MessageBoxW(nullptr, message.c_str(), L"Replay viewer", MB_OK | MB_ICONERROR); return 1;
	}
	if (!viewer.playback.load(log)) {
		MessageBoxW(nullptr, L"Could not replay the validated file in this environment.", L"Replay viewer", MB_OK | MB_ICONERROR); return 1;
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

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show)
{
	try { return runViewer(instance, show); }
	catch (const std::exception&) {
		MessageBoxW(nullptr, L"Could not load or display the replay due to a system or resource error.",
			L"Replay viewer", MB_OK | MB_ICONERROR);
		return 1;
	}
}
