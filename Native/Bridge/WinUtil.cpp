#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"gdi32.lib")
#include <cstring>
#include <set>
#include <utility>
#include "WinUtil.h"
#include "Startup.h"

namespace utvk::platform {
void UnmapPackage::operator()(const std::uint8_t* data) const noexcept {
    UnmapViewOfFile(data);
}

PackageView MapPackage(const wchar_t* path, std::size_t limit, std::size_t& length) noexcept {
    length = 0;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    BY_HANDLE_FILE_INFORMATION info{};
    HANDLE mapping = nullptr;
    if (GetFileInformationByHandle(file, &info) &&
        !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
        info.nFileSizeHigh == 0 && info.nFileSizeLow && info.nFileSizeLow <= limit)
        mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    CloseHandle(file);
    if (!mapping) return {};
    // The view keeps its own reference until the package reader goes away.
    PackageView view(static_cast<const std::uint8_t*>(
        MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, info.nFileSizeLow)));
    CloseHandle(mapping);
    if (view) length = info.nFileSizeLow;
    return view;
}

void* FindExport(const wchar_t* module, const char* symbol) {
    auto handle = GetModuleHandleW(module);
    return handle ? reinterpret_cast<void*>(GetProcAddress(handle, symbol)) : nullptr;
}

void DebugOut(const char* text) {
    OutputDebugStringA(text);
    OutputDebugStringA("\n");
}

void Utf8ToWide(const char* input, wchar_t* output, int capacity) {
    if (!output || capacity < 1) return;
    output[0] = 0;
    if (!input || capacity == 1) return;
    int count = static_cast<int>(strnlen(input, static_cast<size_t>(capacity - 1)));
    while (count && (static_cast<unsigned char>(input[count]) & 0xC0) == 0x80) --count;
    if (count) {
        const int chars = MultiByteToWideChar(CP_UTF8, 0, input, count, output, capacity - 1);
        output[chars] = 0;
    }
}

bool ValidWindow(void* hwnd) {
    DWORD pid = 0;
    return hwnd && GetWindowThreadProcessId(static_cast<HWND>(hwnd), &pid) && pid == GetCurrentProcessId();
}

// WinDrv can erase the viewport while the Vulkan loader, NGX and the first
// level are initializing. Intercept only that erase, only on this viewport,
// until presentation takes over. Never change its shared window class brush.
static bool clearClient(HWND window, HDC dc, DWORD_PTR state) {
    RECT r{};
    if (!dc || !GetClientRect(window, &r) || r.right<=0 || r.bottom<=0) return false;
    const auto& language=splash::detail::translations[state >> 2];
    auto image=splash::render(r.right,r.bottom,language.code,splash::Stage(state & 3));
    // One blit avoids a black flash between phases. Explicit channel masks let
    // GDI read the shared RGBA image without swapping every pixel on the CPU.
    BITMAPV4HEADER bmp{};
    bmp.bV4Size=sizeof bmp;
    bmp.bV4Width=r.right;
    bmp.bV4Height=-r.bottom;
    bmp.bV4Planes=1;
    bmp.bV4BitCount=32;
    bmp.bV4V4Compression=BI_BITFIELDS;
    bmp.bV4RedMask=0xff;
    bmp.bV4GreenMask=0xff00;
    bmp.bV4BlueMask=0xff0000;
    bmp.bV4CSType=LCS_sRGB;
    if (!image.empty() && SetDIBitsToDevice(dc,0,0,r.right,r.bottom,0,0,0,r.bottom,image.data(),
            reinterpret_cast<const BITMAPINFO*>(&bmp),DIB_RGB_COLORS)) return true;
    return PatBlt(dc,0,0,r.right,r.bottom,BLACKNESS)!=FALSE;
}
static LRESULT CALLBACK startupProc(HWND window, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR state) {
    if (msg == WM_ERASEBKGND && clearClient(window, reinterpret_cast<HDC>(w),state)) return TRUE;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(window, startupProc, id);
    return DefSubclassProc(window, msg, w, l);
}
void StartupBackground(void*& painted, void* hwnd, splash::Stage stage) {
    if (painted && painted != hwnd) {
        RemoveWindowSubclass(static_cast<HWND>(painted), startupProc, 1);
        painted = nullptr;
    }
    if (!ValidWindow(hwnd)) return;
    auto window = static_cast<HWND>(hwnd);
    if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) return;
    // Query the live engine language, including command-line overrides. Keep
    // only a table index in Win32 so erases never call back into UE2.
    using GetLanguage = const wchar_t* (*)();
    const auto current = reinterpret_cast<GetLanguage>(FindExport(L"Core.dll","?GetLanguage@UObject@@SAPEB_WXZ"));
    const auto& lang=splash::detail::translation(current ? current() : L"int");
    const DWORD_PTR state = (DWORD_PTR(&lang-splash::detail::translations)<<2) | unsigned(stage);
    if (SetWindowSubclass(window, startupProc, 1, state)) painted = hwnd;
    HDC dc = GetDC(window);
    if (dc) {
        clearClient(window, dc, state);
        GdiFlush();
        ReleaseDC(window, dc);
    }
}

static bool Monitor(void* hwnd, MONITORINFOEXW& info) {
    info.cbSize = sizeof(info);
    auto monitor = MonitorFromWindow(static_cast<HWND>(hwnd), MONITOR_DEFAULTTOPRIMARY);
    return monitor && GetMonitorInfoW(monitor, &info);
}

// Fullscreen uses the existing desktop resolution. Never change the system display mode.
bool DesktopSize(void* hwnd, int& w, int& h) {
    MONITORINFOEXW monitor{};
    if (!Monitor(hwnd, monitor)) return false;
    w = monitor.rcMonitor.right - monitor.rcMonitor.left;
    h = monitor.rcMonitor.bottom - monitor.rcMonitor.top;
    return w > 0 && h > 0;
}

// WinDrv sometimes removes the frame without removing the scaled non-client
// margins from the outer extent. Only correct our own borderless game HWND.
bool FitFullscreen(void* hwnd) {
    static thread_local bool resizing = false;
    const auto window = static_cast<HWND>(hwnd);
    if (resizing || !ValidWindow(hwnd) || IsIconic(window)) return false;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    if (style & (WS_CHILD | WS_CAPTION | WS_THICKFRAME)) return false;
    RECT bounds{};
    MONITORINFOEXW monitor{};
    if (!GetWindowRect(window, &bounds) || !Monitor(hwnd, monitor)) return false;
    const auto& screen = monitor.rcMonitor;
    if (EqualRect(&bounds, &screen)) return false;

    // SetWindowPos synchronously sends WM_SIZE. Do not steal focus on restore
    // or change the display mode, including on monitors with negative origins.
    resizing = true;
    const bool changed = SetWindowPos(window, nullptr, screen.left, screen.top,
        screen.right - screen.left, screen.bottom - screen.top,
        SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE) != FALSE;
    resizing = false;
    return changed;
}

std::wstring DisplayResolutions(void* hwnd) {
    MONITORINFOEXW monitor{};
    const wchar_t* display = Monitor(hwnd, monitor) ? monitor.szDevice : nullptr;
    std::set<std::pair<DWORD, DWORD>> sizes;
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    for (DWORD i = 0; EnumDisplaySettingsW(display, i, &mode); ++i)
        if (mode.dmBitsPerPel == 32 && mode.dmPelsWidth && mode.dmPelsHeight)
            sizes.emplace(mode.dmPelsWidth, mode.dmPelsHeight);
    std::wstring result;
    for (auto [w, h] : sizes) {
        auto word = std::to_wstring(w) + L"x" + std::to_wstring(h);
        if (result.size() + word.size() + 1 > 4000) break;
        if (!result.empty()) result += L' ';
        result += word;
    }
    return result;
}
} // namespace utvk::platform

// The menu can still be active after an automatic game update. Confirm that
// the two already mapped modules match the Win64 layout before registering.
// Full SHA-256 checks run at install time, outside the loader lock.
static bool CompatibleModule(const wchar_t* name,DWORD stamp,DWORD imageSize) {
    auto base=reinterpret_cast<const BYTE*>(GetModuleHandleW(name));
    if(!base)return false;
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return false;
    const auto* pe=reinterpret_cast<const IMAGE_NT_HEADERS64*>(base+dos->e_lfanew);
    return pe->Signature==IMAGE_NT_SIGNATURE && pe->FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 &&
        pe->FileHeader.TimeDateStamp==stamp && pe->OptionalHeader.SizeOfImage==imageSize;
}

// UE2 expects native classes to exist immediately when LoadLibrary returns.
// Only register against loaded engine modules here. DeviceInit prepares Vulkan outside the loader lock.
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    return reason != DLL_PROCESS_ATTACH ||
        (CompatibleModule(L"Engine.dll",0x6AD7BD56,0x6D38000) &&
         CompatibleModule(L"Core.dll",0x6AD7BD41,0x239000) && RegisterVulkanDevice());
}
