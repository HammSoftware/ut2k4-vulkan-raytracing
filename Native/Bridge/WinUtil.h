// Keep Windows SDK typedefs separate from UE2's ABI types.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace utvk::splash { enum class Stage : unsigned; }
namespace utvk::platform {
struct UnmapPackage {
    void operator()(const std::uint8_t* data) const noexcept;
};
using PackageView = std::unique_ptr<const std::uint8_t, UnmapPackage>;
PackageView MapPackage(const wchar_t* path, std::size_t limit, std::size_t& length) noexcept;

void* FindExport(const wchar_t* module, const char* symbol);
void DebugOut(const char* text);
void Utf8ToWide(const char* input, wchar_t* output, int capacity);
bool DesktopSize(void* hwnd, int& w, int& h);
bool ValidWindow(void* hwnd);
void StartupBackground(void*& painted, void* hwnd, splash::Stage stage = {});
bool FitFullscreen(void* hwnd);
std::wstring DisplayResolutions(void* hwnd);
}

bool RegisterVulkanDevice();
