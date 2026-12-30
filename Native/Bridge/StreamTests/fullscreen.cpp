// SPDX-License-Identifier: MPL-2.0
// Standalone Win32 regression test. Run through Native/test_fullscreen.py only.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>
#include "../WinUtil.h"

// WinUtil.cpp also contains the DLL entry point. This program never loads UE2.
bool RegisterVulkanDevice() { return false; }

namespace {
using utvk::platform::FitFullscreen;
const char* desktop;
unsigned moves, sizes;
bool activated, fitting;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void verifyIsolation() {
    char thread[256]{}, input[256]{};
    DWORD bytes = 0;
    HDESK active = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    check(active != nullptr, "Cannot verify input desktop");
    bool ok = GetUserObjectInformationA(active, UOI_NAME, input, sizeof(input), &bytes) &&
        GetUserObjectInformationA(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, thread, sizeof(thread), &bytes) &&
        !std::strcmp(desktop, thread) && _stricmp(input, thread);
    CloseDesktop(active);
    check(ok, "Test desktop is not separate and inactive");
}

LRESULT CALLBACK watch(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_SIZE) ++sizes;
    if (msg == WM_WINDOWPOSCHANGING) {
        ++moves;
        if (fitting && !(reinterpret_cast<WINDOWPOS*>(l)->flags & SWP_NOACTIVATE)) activated = true;
    }
    if (msg == WM_SETFOCUS || (msg == WM_ACTIVATE && LOWORD(w) != WA_INACTIVE) ||
        (msg == WM_SHOWWINDOW && w)) activated = true;
    return DefWindowProcW(hwnd, msg, w, l);
}

struct Hidden {
    HWND h;
    Hidden(DWORD style, RECT r, HWND parent = nullptr) {
        verifyIsolation();
        h = CreateWindowExW(0, L"FitTest", L"", style, r.left, r.top, r.right - r.left,
            r.bottom - r.top, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
        check(h != nullptr && !IsWindowVisible(h), "Failed to create a hidden window");
    }
    ~Hidden() { DestroyWindow(h); }
};

RECT client(HWND h) {
    RECT rect{};
    POINT pt{};
    check(GetClientRect(h, &rect) && ClientToScreen(h, &pt), "Cannot measure client area");
    OffsetRect(&rect, pt.x, pt.y);
    return rect;
}

void fit(HWND h, bool change) {
    verifyIsolation();
    RECT before = client(h);
    unsigned oldMoves = moves, oldSizes = sizes;
    fitting = true;
    bool changed = FitFullscreen(h);
    fitting = false;
    check(changed == change, change ? "Expected correction" : "Unexpected correction");
    check(!activated && !IsWindowVisible(h) && !GetActiveWindow() && !GetFocus(), "Activation or visibility changed");
    if (!change) {
        RECT after = client(h);
        check(EqualRect(&before, &after) && oldMoves == moves && oldSizes == sizes, "No-op moved or resized window");
    }
}

void startupTest() {
    constexpr int width = 1024, height = 256;
    Hidden popup(WS_POPUP, {0, 0, width, height});
    void* startup = nullptr;
    utvk::platform::StartupBackground(startup, popup.h);
    check(startup == popup.h, "Viewport erase handler not attached");
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    check(dc && image && bits, "Cannot create startup test bitmap");
    auto old = SelectObject(dc, image);
    const auto font = GetCurrentObject(dc, OBJ_FONT);
    SetTextColor(dc, RGB(255, 0, 0));
    SetTextAlign(dc, TA_RIGHT | TA_BOTTOM);
    SetBkMode(dc, OPAQUE);
    for (bool initializing : {true,false}) {
        check(PatBlt(dc, 0, 0, width, height, WHITENESS), "Cannot clear test bitmap");
        auto erased = SendMessageW(popup.h, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc), 0);
        GdiFlush();
        check((erased != 0) == initializing, "Incorrect erase handler result");
        check(GetCurrentObject(dc, OBJ_FONT) == font && GetTextColor(dc) == RGB(255, 0, 0) &&
            GetTextAlign(dc) == (TA_RIGHT | TA_BOTTOM) && GetBkMode(dc) == OPAQUE, "Startup changed DC state");
        int left = width, top = height, right = -1, bottom = -1;
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            DWORD rgb = static_cast<const DWORD*>(bits)[y * width + x] & 0xFFFFFFu;
            if (!initializing) check(rgb == 0xFFFFFFu, "Startup drawing persisted after detach");
            if (!rgb || !initializing) continue;
            left = min(left, x); right = max(right, x);
            top = min(top, y); bottom = max(bottom, y);
        }
        if (initializing) {
            check(right - left > 40 && right - left < width / 2 && bottom - top > 5 &&
                bottom - top < height / 2, "Expected loading text on black");
            check(abs(left + right - width) < 16 && abs(top + bottom - height) < 16, "Loading text not centered");
        }
        utvk::platform::StartupBackground(startup, nullptr);
    }
    SelectObject(dc, old);
    DeleteObject(image);
    DeleteDC(dc);
}

void monitorTest(RECT target, std::ofstream& log) {
    const auto w = target.right - target.left, h = target.bottom - target.top;
    RECT large{target.left - 9, target.top - 38, target.right + 9, target.bottom + 9};
    Hidden popup(WS_POPUP, large);
    RECT before = client(popup.h);
    check(EqualRect(&large, &before), "Oversized client fixture mismatch");
    log << w + 18 << 'x' << h + 47 << " at (" << before.left << ',' << before.top << ") -> ";
    auto correct = [&] {
        fit(popup.h, true);
        RECT actual = client(popup.h);
        check(EqualRect(&actual, &target), "Client area does not match monitor bounds");
        fit(popup.h, false);
    };
    correct();
    log << w << 'x' << h << " at (" << target.left << ',' << target.top << ")\n";
    const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
    check(SetWindowPos(popup.h, nullptr, target.left, target.top, w + 18, h + 47, flags), "Cannot resize fixture");
    correct();
    // Simulate removing a frame without setting WS_POPUP. Only the origin is wrong.
    SetWindowLongPtrW(popup.h, GWL_STYLE, 0);
    check(SetWindowPos(popup.h, nullptr, target.left + 21, target.top + 13, w, h,
                       flags | SWP_FRAMECHANGED), "Cannot move fixture");
    check(!(GetWindowLongPtrW(popup.h, GWL_STYLE) & (WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_CHILD)),
          "Not a borderless window");
    correct();

    RECT normal{target.left + 20, target.top + 20, target.left + 640, target.top + 480};
    Hidden framed(WS_OVERLAPPEDWINDOW, normal), caption(WS_POPUP | WS_CAPTION, normal),
        thick(WS_POPUP | WS_THICKFRAME, normal), minimized(WS_POPUP | WS_MINIMIZE, normal),
        child(WS_CHILD, {0, 0, 320, 240}, popup.h);
    check(IsIconic(minimized.h), "Fixture is not minimized");
    for (HWND window : {framed.h, caption.h, thick.h, minimized.h, child.h}) fit(window, false);
}

BOOL CALLBACK collect(HMONITOR, HDC, LPRECT rect, LPARAM destination) {
    reinterpret_cast<std::vector<RECT>*>(destination)->push_back(*rect);
    return TRUE;
}
}

int main(int argc, char** argv) {
    if (argc != 2 || std::strncmp(argv[1], "VkFullscreen_", 13)) return 2;
    desktop = argv[1];
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    std::ofstream log("fullscreen.log");
    try {
        verifyIsolation();
        check(SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2), "Cannot set per-monitor DPI");
        WNDCLASSW cls{};
        cls.lpfnWndProc = watch;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"FitTest";
        check(RegisterClassW(&cls) != 0, "Window class registration failed");
        startupTest();
        std::vector<RECT> monitors;
        check(EnumDisplayMonitors(nullptr, nullptr, collect, reinterpret_cast<LPARAM>(&monitors)) &&
            !monitors.empty(), "No monitor available");
        for (auto rect : monitors) monitorTest(rect, log);
        verifyIsolation();
        log << "PASS: centered loading text on black, DC state and detach, exact client, stable repeat, resize, move, hidden and inactive, excluded window styles.\n";
        return 0;
    } catch (const std::exception& e) {
        log << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
