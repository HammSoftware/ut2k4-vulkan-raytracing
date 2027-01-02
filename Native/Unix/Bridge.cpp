// SPDX-License-Identifier: MPL-2.0
// Adapted from UrGLDrv v0.3.6 by urPackage contributors.
// https://github.com/urpackage-org/UrGLDrv/blob/v0.3.6/src/abi/linux_3374/UrGLRenderDevice.cpp
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// VulkanDrv.VulkanRenderDevice for OldUnreal 3374 RC3 (Linux and macOS).
// Both ports use the Itanium ABI, a 32-bit wchar_t and the game's own SDL3.
#include <dlfcn.h>
#ifndef __APPLE__
#include <elf.h>
#include <link.h>
#endif
#include <chrono>
#include <string_view>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../../external/UrGLDrv/include/ue2_abi_3374_linux.h"
#include "../../external/UrGLDrv/src/gl/gl_backend.h"
#include "../../external/UrGLDrv/src/abi/linux_3374/material_translate.h"

#include "../Renderer.h"

#ifdef __APPLE__
#define ENGINE_SYMBOL(name) asm("_" name)
#else
#define ENGINE_SYMBOL(name) asm(name)
#endif
extern "C" {
struct SDL_Window;
#ifndef __APPLE__
bool SDL_Vulkan_LoadLibrary(const char*);
void SDL_Vulkan_UnloadLibrary();
#endif
std::uint64_t SDL_GetWindowFlags(SDL_Window*);
const char* SDL_GetError(void);
// Leading fields of SDL_DisplayMode; only pointers returned by SDL are read.
struct SDL_DisplayMode {
    std::uint32_t displayID, format;
    int w, h;
};
std::uint32_t SDL_GetPrimaryDisplay(void);
const SDL_DisplayMode* SDL_GetDesktopDisplayMode(std::uint32_t displayID);
SDL_DisplayMode** SDL_GetFullscreenDisplayModes(std::uint32_t displayID, int* count);
void SDL_free(void* memory);


void UObjectBaseConstructor(void*) ENGINE_SYMBOL("_ZN7UObjectC2Ev");
const wchar_t* UObjectGetLanguage() ENGINE_SYMBOL("_ZN7UObject11GetLanguageEv");
extern FArray FNameNames ENGINE_SYMBOL("_ZN5FName5NamesE");
extern UClass UTextureClass ENGINE_SYMBOL("_ZN8UTexture18PrivateStaticClassE");
extern UClass UShaderClass ENGINE_SYMBOL("_ZN7UShader18PrivateStaticClassE");
extern UClass UModifierClass ENGINE_SYMBOL("_ZN9UModifier18PrivateStaticClassE");
extern UClass UCombinerClass ENGINE_SYMBOL("_ZN9UCombiner18PrivateStaticClassE");
extern UClass UProjectorMaterialClass ENGINE_SYMBOL("_ZN18UProjectorMaterial18PrivateStaticClassE");
#ifdef __APPLE__
extern void* UObjectVTable[] ENGINE_SYMBOL("_ZTV7UObject");
void UObjectBaseDtor(void*) ENGINE_SYMBOL("_ZN7UObjectD2Ev");
void UObjectDeletingDtor(void*) ENGINE_SYMBOL("_ZN7UObjectD0Ev");
#else
extern void* URenderDeviceVTable[] ENGINE_SYMBOL("_ZTV13URenderDevice");
void URenderDeviceBaseDtor(void*) ENGINE_SYMBOL("_ZN13URenderDeviceD2Ev");
void UObjectOperatorDelete(void*, std::size_t) ENGINE_SYMBOL("_ZN7UObjectdlEPvm");
#endif
}
#undef ENGINE_SYMBOL

namespace utvk {
const char* gameLanguage() {
    // Capture on the game thread. No pointer into a temporary FString escapes.
    static thread_local char language[4];
    const wchar_t* source = UObjectGetLanguage();
    if (!source) return nullptr;
    for (unsigned i=0; i!=3; ++i) {
        const auto c=source[i] | 32;
        if (c<'a' || c>'z') return nullptr;
        language[i]=static_cast<char>(c);
    }
    language[3]=0;
    return language;
}
}

#define _wcsicmp wcscasecmp
#define _wcsnicmp wcsncasecmp
#include "../Bridge/LevelBsp.inl"
#include "../Bridge/LevelMeshes.inl"
#include "../Bridge/LevelTerrain.inl"
#include "../Bridge/FixtureLights.inl"
#include "../Bridge/RenderInterface.inl"

namespace {
// Decodes UTF-8 to UTF-32, replacing malformed sequences with U+FFFD. Always terminates out.
void Utf8ToWide(const char* in, TCHAR* out, std::size_t capacity) {
    const auto* p = reinterpret_cast<const unsigned char*>(in);
    std::size_t n = 0;
    while (*p && n + 1 < capacity) {
        const unsigned char lead = *p++;
        std::uint32_t cp = 0xFFFD;
        std::uint32_t minimum = 0;
        int extra = 0;
        if (lead < 0x80) {
            cp = lead;
        } else if ((lead & 0xE0) == 0xC0) {
            cp = lead & 0x1Fu;
            extra = 1;
            minimum = 0x80;
        } else if ((lead & 0xF0) == 0xE0) {
            cp = lead & 0x0Fu;
            extra = 2;
            minimum = 0x800;
        } else if ((lead & 0xF8) == 0xF0) {
            cp = lead & 0x07u;
            extra = 3;
            minimum = 0x10000;
        }
        for (; extra > 0 && (*p & 0xC0) == 0x80; --extra) cp = (cp << 6) | (*p++ & 0x3Fu);
        if (extra || cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
        out[n++] = static_cast<TCHAR>(cp);
    }
    out[n] = 0;
}

void Log(const char* message) {
    if (!GLog) {
        std::fprintf(stderr, "%s\n", message);
        return;
    }
    TCHAR wide[1024];
    Utf8ToWide(message, wide, 1024);
    GLog->Logf(L"%s", wide);
}


// SDLDrv 3374 uses different flags for OpenGL, Vulkan and Metal. macOS
// SDL builds can supply CAMetalLayer even when built without Vulkan.
#ifdef __APPLE__
constexpr DWORD kViewportBackend=0x200;
constexpr std::uint64_t kWindowBackend=0x20000000; // SDL_WINDOW_METAL
#else
constexpr DWORD kViewportBackend=0x400;
constexpr std::uint64_t kWindowBackend=0x10000000; // SDL_WINDOW_VULKAN
#endif

struct DeviceState {
    urgl::UrGLBackend backend{&Log};
    urgl::SidecarStore sidecars{&Log};
    FVulkanRenderInterface renderInterface{backend, sidecars};
    FRenderCaps caps{1, 0, 1, 1};
    void* window = nullptr;
    bool initialized = false;
    int width = 0, height = 0;
    bool started = false, frameOpen = false, fullscreen = false;
    void* currentLevel=nullptr;
    std::wstring currentMap;

    DeviceState() {
        backend.SetSidecarPbr(false);
        backend.SetSidecarDiffuse(false);
        sidecars.SetPbrEnabled(false);
        sidecars.SetDiffuseEnabled(false);
        sidecars.SetHeightEnabled(false);
    }
};

} // namespace

class UVulkanRenderDevice : public URenderDevice {
public:
    DeviceState* Device;
    UBOOL Destroyed; // set while tearing down, and for good once destruction starts

    static UClass PrivateStaticClass;
    static void InternalConstructor(void* X);
    void StaticConstructor();
};
static_assert(sizeof(UVulkanRenderDevice) == 0xf8);

namespace {

// Null while tearing down and after destruction, so teardown never rebuilds the state.
DeviceState* StateOf(UVulkanRenderDevice* self) {
    if (!self->Device && !self->Destroyed) {
        try { self->Device = new DeviceState(); }
        catch (...) { return nullptr; }
    }
    return self->Device;
}

int ViewportInt(UViewport* viewport, std::size_t offset) {
    int value = 0;
    std::memcpy(&value, reinterpret_cast<const BYTE*>(viewport) + offset, sizeof(value));
    return value;
}

void* ViewportSlot(UViewport* viewport, std::size_t slot) {
    return (*reinterpret_cast<void***>(viewport))[slot];
}

SDL_Window* ViewportWindow(UViewport* viewport) {
    using Fn = void* (*)(UViewport*);
    return static_cast<SDL_Window*>(
        reinterpret_cast<Fn>(ViewportSlot(viewport, kViewportGetWindowSlot))(viewport));
}

bool EnsureSurface(DeviceState& s, UViewport* viewport) {
    SDL_Window* window=ViewportWindow(viewport);
    const int width=ViewportInt(viewport, kViewportSizeXOffset);
    const int height=ViewportInt(viewport, kViewportSizeYOffset);
    if (!s.initialized || !window || width<=0 || height<=0) return false;
    if (s.started && s.window==window && s.width==width && s.height==height)
        return true;
    if (!(SDL_GetWindowFlags(window) & kWindowBackend)) {
        Log("VulkanDrv: SDL window does not support the requested backend");
        return false;
    }
    if (!urgl::StartVulkan(s.backend, window, width, height, nullptr)) {
        urgl::StopVulkan(s.backend);
        s.started=false;
        s.window=nullptr;
        return false;
    }
    s.started=true;
    s.window=window;
    s.width=width;
    s.height=height;
    return true;
}

void CleanupDevice(UVulkanRenderDevice* self) {
    if (!self || !self->Device) return;
    auto* s = std::exchange(self->Device, nullptr);
    const UBOOL wasDestroyed=std::exchange(self->Destroyed, 1);
    s->renderInterface.SetCurrentViewport(nullptr);
    if (s->started) urgl::StopVulkan(s->backend);
    urgl_linux::ClearTextureAnalysis();
#ifndef __APPLE__
    if (s->initialized) SDL_Vulkan_UnloadLibrary();
#endif
    delete s;
    self->Destroyed=wasDestroyed;
}

// D1 and D0 are distinct under the Itanium ABI. On macOS only Core's
// UObject destructors are exported. There are no owned resources in
// the two intermediate base classes beyond ConditionalDestroy.
void DeviceDtorComplete(UVulkanRenderDevice* self) {
    self->Destroyed = 1;
    CleanupDevice(self);
#ifdef __APPLE__
    UObjectBaseDtor(self);
#else
    URenderDeviceBaseDtor(self);
#endif
}

void DeviceDtorDeleting(UVulkanRenderDevice* self) {
#ifdef __APPLE__
    self->Destroyed = 1;
    CleanupDevice(self);
    UObjectDeletingDtor(self);
#else
    DeviceDtorComplete(self);
    UObjectOperatorDelete(self, sizeof(UVulkanRenderDevice));
#endif
}

UBOOL DeviceInit(UVulkanRenderDevice* self) {
    if (!self) return 0;
    try {
        auto* s=StateOf(self);
        if (!s) return 0;
#ifndef __APPLE__
        // Hold one loader reference until all Vulkan objects are gone.
        if (!s->initialized && !SDL_Vulkan_LoadLibrary(nullptr)) {
            Log(SDL_GetError());
            return 0;
        }
#endif
        s->initialized=true;
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsCubemapsOffset, 1);
        // v3374 suppresses BSP projector batches without this depth-bias
        // capability. The Vulkan pipeline applies the per-draw Z bias.
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsZTrickOffset, 1);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsRenderTargetsOffset, 1);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsAuxRenderTargetsOffset, 0);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsNpotOffset, 1);
        Log("VulkanDrv: Init (UT2004 v3374 SDL3)");
        return 1;
    } catch (...) {
        Log("VulkanDrv: device initialization failed");
        return 0;
    }
}

INT ResizeViewport(UViewport* vp, UBOOL fullscreen, INT w, INT h, UBOOL save) {
    using ResizeFn = INT (*)(UViewport*, DWORD, INT, INT, INT);
    constexpr DWORD blitFlags=0x100u | kViewportBackend;
    return reinterpret_cast<ResizeFn>(ViewportSlot(vp, kViewportResizeSlot))(
        vp, blitFlags | (fullscreen ? 1u : 0u), w, h, save);
}

UBOOL DeviceSetRes(UVulkanRenderDevice* self, UViewport* viewport, INT newX, INT newY,
                   UBOOL fullscreen, INT, UBOOL saveSize) {
    if (!self || !self->Device || !viewport) return 0;
    auto& s=*self->Device;
    if (s.frameOpen || !s.initialized) return 0;
    try {
        const int oldX=s.width, oldY=s.height;
        if (!ResizeViewport(viewport, fullscreen, newX, newY, saveSize)) return 0;
        if (!EnsureSurface(s,viewport)) {
            if (oldX>0 && oldY>0 && ResizeViewport(viewport, s.fullscreen, oldX, oldY, saveSize))
                EnsureSurface(s,viewport);
            return 0;
        }
        s.fullscreen=fullscreen!=0;
        GIsOpenGL=0;
        GIsPixomatic=0;
        return 1;
    } catch (...) {
        Log("VulkanDrv: exception during SetRes");
        return 0;
    }
}

void DeviceExit(UVulkanRenderDevice* self, UViewport*) { CleanupDevice(self); }

using DestroyFn = void (*)(UVulkanRenderDevice*);
DestroyFn gBaseDestroy = nullptr;

void DeviceDestroy(UVulkanRenderDevice* self) {
    self->Destroyed=1;
    CleanupDevice(self);
    if (gBaseDestroy) gBaseDestroy(self);
}

void DeviceFlush(UVulkanRenderDevice* self, UViewport*) {
    if (!self || !self->Device) return;
    auto& s = *self->Device;
    if (s.started) s.backend.FlushAllResources();
    s.sidecars.Clear();
    urgl_linux::ClearTextureAnalysis();
}

void DeviceFlushResource(UVulkanRenderDevice* self, QWORD cacheId) {
    if (!self || !self->Device) return;
    auto& s = *self->Device;
    if (s.started) s.backend.FlushResource(cacheId);
    s.sidecars.Forget(cacheId);
    urgl_linux::ForgetTextureAnalysis(cacheId);
}

UBOOL DeviceResourceCached(UVulkanRenderDevice* self, QWORD cacheId) {
    return self && self->Device && self->Device->started &&
           self->Device->backend.ResourceCached(cacheId);
}

// Copies the user's Brightness/Contrast/Gamma from UClient; implausible values are ignored.
void SyncViewportGamma(UViewport* viewport, urgl::UrGLBackend& backend) {
    const void* client = ReadOffset<void*>(viewport, kUObjectOuterOffset);
    if (!client) return;
    const FLOAT brightness = ReadOffset<FLOAT>(client, kUClientBrightnessOffset);
    const FLOAT contrast = ReadOffset<FLOAT>(client, kUClientContrastOffset);
    const FLOAT gamma = ReadOffset<FLOAT>(client, kUClientGammaOffset);
    const auto inRange = [](FLOAT v, FLOAT lo, FLOAT hi) {
        return std::isfinite(v) && v >= lo && v <= hi;
    };
    if (!inRange(brightness, -2.0f, 4.0f) || !inRange(contrast, 0.0f, 4.0f) ||
        !inRange(gamma, 0.05f, 10.0f)) {
        return;
    }
    backend.SetColorCorrection(brightness, contrast, gamma);
}

void DeviceUpdateGamma(UVulkanRenderDevice* self, UViewport* viewport) {
    if (self && self->Device && viewport) SyncViewportGamma(viewport, self->Device->backend);
}

void DeviceRestoreGamma(UVulkanRenderDevice* self) {
    if (self && self->Device) self->Device->backend.SetColorCorrection(0.5f, 0.5f, 1.0f);
}

FRenderInterface* DeviceLock(UVulkanRenderDevice* self, UViewport* viewport, BYTE*, INT* hitSize) {
    if (hitSize) *hitSize = 0;
    if (!self || !self->Device || !viewport) return nullptr;
    auto& s = *self->Device;
    try {
        if (!s.frameOpen) {
            if (!EnsureSurface(s, viewport)) return nullptr;
            SyncViewportGamma(viewport, s.backend);
            IdentifyLevel(s,viewport);
            s.backend.BeginFrame(s.width, s.height);
            LoadRayLevel(s);
            urgl::SetLightTime(s.backend,ViewportTimeSeconds(viewport));
            s.frameOpen = true;
        }
        // Unlock may be followed by another Lock before the engine asks to present.
        s.renderInterface.SetCurrentViewport(viewport,!_wcsicmp(s.currentMap.c_str(),L"DM-Gael"));
        return &s.renderInterface;
    } catch (...) {
        Log("VulkanDrv: exception during Lock");
        return nullptr;
    }
}

void DeviceUnlock(UVulkanRenderDevice* self, FRenderInterface*) {
    if (self && self->Device) self->Device->renderInterface.SetCurrentViewport(nullptr);
}

void DevicePresent(UVulkanRenderDevice* self, UViewport*) {
    if (!self || !self->Device) return;
    auto& s = *self->Device;
    if (!std::exchange(s.frameOpen, false)) return;
    try {
        s.backend.EndFrame(); // Includes vkQueuePresentKHR.
        s.renderInterface.ReportTimings();
    } catch (...) {
        Log("VulkanDrv: exception during Present");
    }
}

void DeviceReadPixels(UVulkanRenderDevice* self, UViewport* viewport, FColor* pixels, UBOOL flipped) {
    if (!self || !self->Device || !viewport || !pixels) return;
    auto& s = *self->Device;
    if (!s.started || s.window != ViewportWindow(viewport) ||
        s.width != ViewportInt(viewport, kViewportSizeXOffset) ||
        s.height != ViewportInt(viewport, kViewportSizeYOffset)) return;
    s.backend.ReadPixels(s.width, s.height, reinterpret_cast<std::uint8_t*>(pixels), flipped != 0);
}

void DeviceSetEmulationMode(UVulkanRenderDevice*, EHardwareEmulationMode) {}

FRenderCaps* DeviceGetRenderCaps(UVulkanRenderDevice* self) {
    if (DeviceState* s = StateOf(self)) return &s->caps;
    static FRenderCaps destroyedCaps{1, 0, 1, 1}; // the engine dereferences the result
    return &destroyedCaps;
}

// Unique resolutions of the primary display, smallest first, as "WxH WxH ...".
std::wstring DisplayResolutions() {
    std::vector<std::pair<int, int>> sizes;
    const std::uint32_t display = SDL_GetPrimaryDisplay();
    if (const SDL_DisplayMode* desktop = SDL_GetDesktopDisplayMode(display)) {
        sizes.emplace_back(desktop->w, desktop->h);
    }
    int count = 0;
    if (SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(display, &count)) {
        for (int i = 0; i < count; ++i) sizes.emplace_back(modes[i]->w, modes[i]->h);
        SDL_free(modes);
    }
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());

    std::wstring out;
    for (const auto& [w, h] : sizes) {
        if (w <= 0 || h <= 0) continue;
        const std::wstring entry = std::to_wstring(w) + L'x' + std::to_wstring(h);
        if (out.size() + entry.size() + 1 > 4000) break; // Logf formats into a fixed buffer
        if (!out.empty()) out += L' ';
        out += entry;
    }
    return out;
}

UBOOL DeviceExec(UVulkanRenderDevice* self, const TCHAR* cmd, FOutputDevice* ar) {
    if (!self || !cmd) return 0;
    if (IsDeviceCommand(cmd, "VULKANVERSION", true)) {
        if (ar) ar->Logf(L"%s", UTVK_VERSION_WIDE);
        return 1;
    }
    try {
        if (IsDeviceCommand(cmd, "GETRES")) {
            if (ar) ar->Logf(L"%s", DisplayResolutions().c_str());
            return 1;
        }
        const std::wstring_view line(cmd);
        if (line != L"VULKANMENU" && line.substr(0,11) != L"VULKANMENU ") return 0;
        // No frame-generation providers in the SDL build.
        if (line == L"VULKANMENU FPS") return 1;
        auto* s=self->Device;
        const auto result=s && s->started ? urgl::ExecVulkan(s->backend,cmd) : "VKM1 UNAVAILABLE";
        if (result.empty()) return 0;
        if (ar) ar->Logf(L"%s", std::wstring(result.begin(),result.end()).c_str());
        return 1;
    } catch (...) {
        if (ar) ar->Logf(L"VKM1 ERROR");
        return 1;
    }
}

UBOOL DeviceExecThunk(void* execThis, const TCHAR* cmd, FOutputDevice* ar) {
    auto* self = reinterpret_cast<UVulkanRenderDevice*>(static_cast<BYTE*>(execThis) - kUObjectSize);
    return DeviceExec(self, cmd, ar);
}

#ifndef __APPLE__
// --- vtable and class registration ------------------------------------------
[[noreturn]] void AbiFailure(const char* what) {
    std::fprintf(stderr, "VulkanDrv: ABI check failed: %s\n", what);
    std::abort();
}

std::size_t SymbolSize(const void* address) {
    Dl_info info{};
    const ElfW(Sym)* symbol = nullptr;
    if (!dladdr1(address, &info, reinterpret_cast<void**>(const_cast<ElfW(Sym)**>(&symbol)),
                 RTLD_DL_SYMENT) || !symbol || info.dli_saddr != address)
        return 0;
    return symbol->st_size;
}

#else
// USubsystem::Tick is inline and empty on this build.
void Tick(UVulkanRenderDevice*,float) {}
#endif

void** DeviceVTable() {
    static void* table[kVtEntries];
    static const bool built = [] {
#ifdef __APPLE__
        // Engine.dylib keeps the abstract URenderDevice vtable private.
        // Entries 0..27 are inherited from Core. Render-device RTTI is
        // private on Apple Silicon. Keep the public UObject RTTI on
        // both address points. UE2 identifies devices by their UClass.
        static_assert(kVtEntries == 47 && SLOT_Init == 29);
        std::memcpy(table, UObjectVTable, 28*sizeof(void*));
        table[kVtExecAddressPoint-1]=table[1];
        table[28]=reinterpret_cast<void*>(&Tick);
        table[kVtExecOffsetToTop]=reinterpret_cast<void*>(-std::intptr_t(kUObjectSize));
#else
        if (SymbolSize(URenderDeviceVTable) != sizeof(table))
            AbiFailure("URenderDevice vtable size");
        std::memcpy(table, URenderDeviceVTable, sizeof(table));
        Dl_info slot{};
        if (!dladdr(table[SLOT_ResourceCached], &slot) || !slot.dli_sname ||
            std::strcmp(slot.dli_sname, "_ZN13URenderDevice14ResourceCachedEm") != 0)
            AbiFailure("URenderDevice vtable slot numbering");
        if (reinterpret_cast<std::intptr_t>(table[kVtExecOffsetToTop]) !=
            -static_cast<std::intptr_t>(kUObjectSize))
            AbiFailure("FExec offset");
        // Both destructor slots must come from Engine.so, like the ResourceCached slot above.
        Dl_info complete{}, deleting{};
        if (!dladdr(table[kVtPrimary], &complete) || !dladdr(table[kVtPrimary + 1], &deleting) ||
            complete.dli_fbase != slot.dli_fbase || deleting.dli_fbase != slot.dli_fbase)
            AbiFailure("URenderDevice destructor slots");

#endif
        const auto set = [](int slot, auto* fn) {
            table[slot] = reinterpret_cast<void*>(fn);
        };
        gBaseDestroy = reinterpret_cast<DestroyFn>(table[10]); // UObject::Destroy slot
        set(10, &DeviceDestroy);
        set(kVtPrimary, &DeviceDtorComplete);     // primary slot 0: D1
        set(kVtPrimary + 1, &DeviceDtorDeleting); // primary slot 1: D0
        set(SLOT_Init, &DeviceInit);
        set(SLOT_SetRes, &DeviceSetRes);
        set(SLOT_Exit, &DeviceExit);
        set(SLOT_Flush, &DeviceFlush);
        set(SLOT_FlushResource, &DeviceFlushResource);
        set(SLOT_ResourceCached, &DeviceResourceCached);
        set(SLOT_UpdateGamma, &DeviceUpdateGamma);
        set(SLOT_RestoreGamma, &DeviceRestoreGamma);
        set(SLOT_Exec, &DeviceExec);
        set(SLOT_Lock, &DeviceLock);
        set(SLOT_Unlock, &DeviceUnlock);
        set(SLOT_Present, &DevicePresent);
        set(SLOT_ReadPixels, &DeviceReadPixels);
        set(SLOT_SetEmulationMode, &DeviceSetEmulationMode);
        set(SLOT_GetRenderCaps, &DeviceGetRenderCaps);
        table[kVtExecAddressPoint] = reinterpret_cast<void*>(&DeviceExecThunk);
        return true;
    }();
    (void)built;
    return table;
}

// Evaluated before the UClass constructor writes into our static storage.
DWORD CheckedInstanceSize() {
#ifdef __APPLE__
    // Mach-O symbols have no st_size. Both RC3 slices reserve 2504 bytes.
    static_assert(sizeof(UClass) >= 0x9c8);
#else
    const std::size_t realClassSize = SymbolSize(&URenderDevice::PrivateStaticClass);
    if (!realClassSize || realClassSize > sizeof(UClass)) AbiFailure("sizeof(UClass)");
#endif
    return sizeof(UVulkanRenderDevice);
}

} // namespace

void UVulkanRenderDevice::InternalConstructor(void* X) {
    if (!X) return;
    UObjectBaseConstructor(X);
    auto* self = static_cast<UVulkanRenderDevice*>(X);
    void** table = DeviceVTable();
    void** primary = table + kVtPrimary;
    std::memcpy(X, &primary, sizeof(primary));
    self->ExecBase.VTable = table + kVtExecAddressPoint;
    self->Device = nullptr;
    self->Destroyed = 0;
}

void UVulkanRenderDevice::StaticConstructor() {}

extern "C" {
const TCHAR* GPackageVulkanDrv = L"VulkanDrv";
BYTE GLoadedVulkanDrv = 0;
}

UClass UVulkanRenderDevice::PrivateStaticClass(
    EC_NativeConstructor, CheckedInstanceSize(), 0x4u /* CLASS_Config */,
    &URenderDevice::PrivateStaticClass, &UObject::PrivateStaticClass, FGuid{0, 0, 0, 0},
    L"VulkanRenderDevice", GPackageVulkanDrv, L"VulkanDrv",
    0x04084004u /* Public | Standalone | Transient | Native | Marked */,
    &UVulkanRenderDevice::InternalConstructor,
    static_cast<void (UObject::*)()>(&UVulkanRenderDevice::StaticConstructor));

extern "C" {
UClass* autoclassUVulkanRenderDevice = &UVulkanRenderDevice::PrivateStaticClass;
}
