// SPDX-License-Identifier: MPL-2.0
// Standalone Win32 regression test. Run through Native/test_fullscreen.py only.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>
#include "../WinUtil.h"
#include "../Startup.h"

// WinUtil.cpp also contains the DLL entry point. This program never loads UE2.
bool RegisterVulkanDevice() { return false; }

namespace {
using utvk::platform::FitFullscreen;
const char* desktop;
const char* station;
unsigned moves, sizes;
bool activated, fitting;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void verifyIsolation() {
    char thread[256]{}, name[256]{};
    DWORD bytes = 0;
    USEROBJECTFLAGS flags{};
    const auto windowStation=GetProcessWindowStation();
    check(GetUserObjectInformationA(windowStation,UOI_FLAGS,&flags,sizeof(flags),&bytes) &&
          !(flags.dwFlags & WSF_VISIBLE) &&
          GetUserObjectInformationA(windowStation,UOI_NAME,name,sizeof(name),&bytes) &&
          !std::strcmp(station,name) && _stricmp(name,"WinSta0") &&
          GetUserObjectInformationA(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,thread,sizeof(thread),&bytes) &&
          !std::strcmp(desktop,thread),"Test desktop is not on the private noninteractive station");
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

void startupTest(int width, int height, const char* output=nullptr) {
    using namespace utvk::splash;
    Hidden popup(WS_POPUP, {0, 0, width, height});
    void* startup = nullptr;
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
    for (unsigned phase=0;phase<=4;++phase) {
        const bool initializing=phase<4;
        if (initializing) {
            utvk::platform::StartupBackground(startup, popup.h,Stage(phase));
            check(startup == popup.h, "Viewport erase handler not attached");
        } else utvk::platform::StartupBackground(startup,nullptr);
        check(PatBlt(dc, 0, 0, width, height, WHITENESS), "Cannot clear test bitmap");
        auto erased = SendMessageW(popup.h, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc), 0);
        GdiFlush();
        check((erased != 0) == initializing, "Incorrect erase handler result");
        check(GetCurrentObject(dc, OBJ_FONT) == font && GetTextColor(dc) == RGB(255, 0, 0) &&
            GetTextAlign(dc) == (TA_RIGHT | TA_BOTTOM) && GetBkMode(dc) == OPAQUE, "Startup changed DC state");
        auto expected=render(width,height,"int",Stage(phase));
        int left = width, top = height, right = -1, bottom = -1, green=0;
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
            DWORD rgb = static_cast<const DWORD*>(bits)[y * width + x] & 0xFFFFFFu;
            if (!initializing) check(rgb == 0xFFFFFFu, "Startup drawing persisted after detach");
            if (!initializing) continue;
            auto pixel = expected[y*width+x];
            check(rgb == ((pixel & 255) << 16 | (pixel & 0xff00) | ((pixel >> 16) & 255)), "Incorrect startup pixels");
            if (pixel == detail::mint) ++green;
            if ((rgb & 255)<100) continue;
            left = std::min(left, x); right = std::max(right, x);
            top = std::min(top, y); bottom = std::max(bottom, y);
        }
        if (initializing) {
            check(green>50 && left>0 && right<width-1 && top>0 && bottom<height-1 && right-left>60 &&
                  bottom-top>50,"Clipped or missing splash");
            check(abs(left+right-width)<8 && abs(top+bottom-height)<height/10,"Splash not centered");
            if (output && !phase) {
                std::ofstream file(output,std::ios::binary);
                BITMAPFILEHEADER header{};
                header.bfType=0x4d42;
                header.bfOffBits=sizeof(header)+sizeof(info.bmiHeader);
                header.bfSize=header.bfOffBits+width*height*4;
                file.write(reinterpret_cast<const char*>(&header),sizeof(header));
                file.write(reinterpret_cast<const char*>(&info.bmiHeader),sizeof(info.bmiHeader));
                file.write(static_cast<const char*>(bits),width*height*4);
                check(file.good(),"Preview write failed");
            }
        }
    }
    SelectObject(dc, old);
    DeleteObject(image);
    DeleteDC(dc);
}

void captions() {
    using namespace utvk::splash;
    std::array<std::uint16_t,12> linear{};
    writeScRGB({0xff0000ffu,0xff00ff00u,0xff800000u},linear.data());
    check(linear==std::array<std::uint16_t,12>{
        0x4000,0,0,0x3c00, 0,0x4000,0,0x3c00, 0,0,0x36e8,0x3c00},
        "Wrong scRGB startup brightness or channel order");
    check(render(0,128,"int").empty() && render(40000,40000,"int").empty(), "Invalid size");
    check(render(640,480,nullptr)==render(640,480,"???"),"English fallback failed");
    check(render(640,480,"det")==render(640,480,L"DeT"),"Mixed case language code failed");
    for (auto& lang : detail::translations) {
        check(&detail::translation(lang.code)==&lang,"Invalid language key");
        for (unsigned i=0;i<4;++i) {
            auto image=render(640,480,lang.code,Stage(i));
            check(!image.empty(),"Missing splash image");
            // Version sits between the credit and progress marks at 0.78x.
            int first=640,last=-1;
            for (int y=293;y<312;++y) for (int x=0;x<640;++x)
                if (((image[y*640+x]>>8)&255)>96) {
                    first=std::min(first,x); last=std::max(last,x);
                }
            const int digits=int(std::wstring_view(UTVK_VERSION_WIDE).size())-2;
            check(abs(first+last-639)<6 && abs(last-first-int((18+11*digits)*.78f))<5,
                  "Release number missing, truncated or off center");
            int bright=0;
            for (int y=330;y<480;++y) for (int x=0;x<640;++x)
                if ((image[y*640+x]&255)>128) ++bright;
            check(bright>35,"Missing translation");
        }
    }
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
    if (argc != 3 || std::strncmp(argv[2], "HammTest_", 9)) return 2;
    station=argv[1];
    desktop=argv[2];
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
        captions();
        startupTest(1024,256);
        startupTest(641,481);
        startupTest(1920,1080,"startup.bmp");
        std::vector<RECT> monitors;
        check(EnumDisplayMonitors(nullptr, nullptr, collect, reinterpret_cast<LPARAM>(&monitors)) &&
            !monitors.empty(), "No monitor available");
        for (auto rect : monitors) monitorTest(rect, log);
        verifyIsolation();
        log << "PASS: 20 languages, four startup phases, RGBA and GDI pixels, DC state and detach, exact client, stable repeat, resize, move, hidden and inactive, excluded window styles.\n";
        return 0;
    } catch (const std::exception& e) {
        log << "FAIL: " << e.what() << '\n';
        return 1;
    }
}
