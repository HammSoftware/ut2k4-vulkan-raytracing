// SPDX-License-Identifier: MPL-2.0
// Adapted from UrGLDrv v0.3.6 by urPackage contributors.
// https://github.com/urpackage-org/UrGLDrv/blob/v0.3.6/src/abi/win64_3374/UrGLRenderDevice.cpp
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// VulkanDrv.VulkanRenderDevice for OldUnreal UT2004 v3374, Windows x86-64.
//
// The URenderDevice vtables exported by Engine.dll are cloned and the device slots replaced.
// Under the MSVC x64 ABI a free function taking `this` as its first argument is directly
// call-compatible with a member function.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../../external/UrGLDrv/include/ue2_abi_3374_win64.h"
#include "../../external/UrGLDrv/src/gl/gl_backend.h"
#include "../../external/UrGLDrv/src/abi/linux_3374/material_translate.h"
#include "WinUtil.h"
#include "Startup.h"
#include "VulkanVersion.h"
#include "../Renderer.h"
#define UTVK_MAP_PACKAGES
#include "LevelBsp.inl"
#include "LevelMeshes.inl"
#include "LevelTerrain.inl"
#include "FixtureLights.inl"
#include <string_view>

#include "RenderInterface.inl"

extern "C" {
__declspec(dllexport) const wchar_t* GPackageVulkanDrv = L"VulkanDrv";
__declspec(dllexport) void* autoclassUVulkanRenderDevice = nullptr;
}

namespace {

using urgl_win64::gImports;

void Log(const char* message) {
    FOutputDevice* out = gImports.log ? *gImports.log : nullptr;
    if (!out || !gImports.logf) {
        utvk::platform::DebugOut(message);
        return;
    }
    TCHAR wide[1024];
    utvk::platform::Utf8ToWide(message, wide, 1024);
    gImports.logf(out, L"%s", wide);
}

// --- device -----------------------------------------------------------------
struct DeviceState {
    std::unique_ptr<utvk::Renderer> preparing;
    urgl::UrGLBackend backend{&Log};
    urgl::SidecarStore sidecars{&Log};
    FVulkanRenderInterface renderInterface{backend, sidecars};
    FRenderCaps caps{1, 0, 1, 1};
    void* window = nullptr;
    void* startupWindow = nullptr;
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

struct UVulkanRenderDevice : URenderDevice {
    DeviceState* Device;
};
static_assert(sizeof(UVulkanRenderDevice) == 0xf0);

DeviceState& StateOf(UVulkanRenderDevice* self) {
    if (!self->Device) self->Device = new DeviceState();
    return *self->Device;
}

int ViewportInt(UViewport* viewport, std::size_t offset) {
    return ReadOffset<INT>(viewport, offset);
}

void* ViewportWindow(UViewport* viewport) {
    using Fn = void* (*)(UViewport*);
    return reinterpret_cast<Fn>(VTableSlot(viewport, kViewportGetWindowSlot))(viewport);
}

bool EnsureSurface(DeviceState& s, UViewport* viewport) {
    void* window = ViewportWindow(viewport);
    // Re-check after Alt+Tab as WinDrv also restores its cached frame size
    // without calling SetRes. Do this before creating or acquiring a swapchain.
    if (s.fullscreen && utvk::platform::FitFullscreen(window))
        Log("VulkanDrv: fitted borderless viewport to monitor");
    const int width = ViewportInt(viewport, kViewportSizeXOffset);
    const int height = ViewportInt(viewport, kViewportSizeYOffset);
    if (!utvk::platform::ValidWindow(window) || width <= 0 || height <= 0) return false;
    if (s.started && s.window == window && s.width == width && s.height == height)
        return true;
    if (!s.started)
        utvk::platform::StartupBackground(s.startupWindow, window,utvk::splash::Stage::Vulkan);
    if (!urgl::StartVulkan(s.backend, window, width, height,std::move(s.preparing))) {
        // Drop stale dimensions even if resizing a previously working swapchain failed.
        utvk::platform::StartupBackground(s.startupWindow, nullptr);
        s.window = nullptr;
        return false;
    }
    if (s.startupWindow)
        utvk::platform::StartupBackground(s.startupWindow, window,utvk::splash::Stage::Scene);
    s.started = true;
    s.window = window;
    s.width = width;
    s.height = height;
    return true;
}

void CleanupDevice(UVulkanRenderDevice* self) {
    if (!self || !self->Device) return;
    auto* s = std::exchange(self->Device, nullptr);
    utvk::platform::StartupBackground(s->startupWindow, nullptr);
    s->renderInterface.SetCurrentViewport(nullptr);
    if (s->started) urgl::StopVulkan(s->backend);
    urgl_linux::ClearTextureAnalysis();
    delete s;
}

// --- URenderDevice slots ----------------------------------------------------
UBOOL DeviceInit(UVulkanRenderDevice* self) {
    if (!self) return 0;
    try {
        auto& state=StateOf(self);
        if(!state.started&&!state.preparing)state.preparing=std::make_unique<utvk::Renderer>();
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsCubemapsOffset, 1);
        // v3374 suppresses BSP projector batches without this depth-bias
        // capability. The Vulkan pipeline applies the per-draw Z bias.
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsZTrickOffset, 1);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsRenderTargetsOffset, 1);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsAuxRenderTargetsOffset, 0);
        WriteOffset<UBOOL>(self, kRenderDeviceSupportsNpotOffset, 1);
        Log("VulkanDrv: Init (UT2004 v3374 Win64)");
        return 1;
    } catch (...) {
        Log("VulkanDrv: device initialization failed");
        return 0;
    }
}

UBOOL DeviceSetRes(UVulkanRenderDevice* self, UViewport* viewport, INT newX, INT newY,
                   UBOOL fullscreen, INT /*colorBytes*/, UBOOL saveSize) {
    if (!self || !viewport) return 0;
    try {
        DeviceState& s = StateOf(self);
        if (s.frameOpen) return 0;
        if (fullscreen && !utvk::platform::DesktopSize(ViewportWindow(viewport), newX, newY))
            return 0;
        // WinDrv's 0x80 blit flag requests an HWND with presentation owned by the renderer.
        // No driver global or system display mode is changed.
        using ResizeFn = INT (*)(UViewport*, DWORD, INT, INT, INT);
        const auto resize = reinterpret_cast<ResizeFn>(VTableSlot(viewport, kViewportResizeSlot));
        const bool wasFullscreen = s.fullscreen;
        s.fullscreen = fullscreen != 0;
        if (!s.started) utvk::platform::StartupBackground(s.startupWindow, ViewportWindow(viewport));
        if (!resize(viewport, kBlitOpenGL | (fullscreen ? kBlitFullscreen : 0u),
                    newX, newY, saveSize)) {
            s.fullscreen = wasFullscreen;
            utvk::platform::StartupBackground(s.startupWindow, nullptr);
            Log("VulkanDrv: ResizeViewport failed");
            return 0;
        }
        if (!EnsureSurface(s, viewport)) {
            Log("VulkanDrv: cannot initialize the viewport surface");
            return 0;
        }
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
            if (s.startupWindow)
                utvk::platform::StartupBackground(s.startupWindow, s.window,utvk::splash::Stage::Frame);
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
        if (s.startupWindow && urgl::HasPresented(s.backend))
            utvk::platform::StartupBackground(s.startupWindow, nullptr);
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
    return &StateOf(self).caps;
}

UBOOL DeviceExec(void* execThis, const TCHAR* cmd, FOutputDevice* ar) {
    if (!execThis || !cmd) return 0;
    if (IsDeviceCommand(cmd, "VULKANVERSION", true)) {
        if (ar && gImports.logf) gImports.logf(ar, L"%s", UTVK_VERSION_WIDE);
        return 1;
    }
    const bool resolutions = IsDeviceCommand(cmd, "GETRES");
    if (!resolutions) {
        const std::wstring_view line(cmd);
        if (line != L"VULKANMENU" && line.substr(0, 11) != L"VULKANMENU ") return 0;
    }
    // URenderDevice's FExec secondary base immediately follows UObject.
    auto* self = reinterpret_cast<UVulkanRenderDevice*>(static_cast<BYTE*>(execThis) - kUObjectSize);
    auto* s = self->Device;
    try {
        std::wstring response;
        if (std::wstring_view(cmd)==L"VULKANMENU FPS") {
            const unsigned rate=s&&s->started?urgl::FramegenRate(s->backend):0;
            if (!rate) return 1;
            // Win64 3374: follow the engine's active STAT FPS and STAT FPOS,
            // including the alternate position. No independent toggle state.
            static auto engine=utvk::platform::FindExport(L"Engine.dll","?GEngine@UEngine@@2PEAV1@EA");
            static auto stats=utvk::platform::FindExport(L"Engine.dll","?GStats@@3VFStats@@A");
            const auto* instance=engine?ReadOffset<const void*>(engine,0):nullptr;
            if (!instance || !stats || !ReadOffset<int>(instance,0x78)) return 1;
            if (ar && gImports.logf)
                gImports.logf(ar,L"%u %d %d",rate,ReadOffset<int>(stats,4),ReadOffset<int>(stats,8));
            return 1;
        }
        if (resolutions) {
            response = utvk::platform::DisplayResolutions(s ? s->window : nullptr);
        } else {
            const std::string result = s && s->started
                ? urgl::ExecVulkan(s->backend, cmd) : "VKM1 UNAVAILABLE";
            if (result.empty()) return 0;
            response.assign(result.begin(), result.end()); // Protocol is ASCII.
        }
        if (ar && gImports.logf) gImports.logf(ar, L"%s", response.c_str());
    } catch (...) {
        if (!resolutions && ar && gImports.logf) gImports.logf(ar, L"VKM1 ERROR");
    }
    return 1;
}

// --- vtable and class registration ------------------------------------------
alignas(16) UClass gClassStorage;
void* gVTable[SLOT_Count];
void* gExecVTable[1];

void BuildVTables() {
    std::memcpy(gVTable, gImports.renderDeviceVTable, sizeof(gVTable));
    gExecVTable[0] = reinterpret_cast<void*>(&DeviceExec);

    const auto set = [](int slot, auto* fn) { gVTable[slot] = reinterpret_cast<void*>(fn); };
    gBaseDestroy = reinterpret_cast<DestroyFn>(gVTable[SLOT_Destroy]);
    set(SLOT_Destroy, &DeviceDestroy);
    set(SLOT_Init, &DeviceInit);
    set(SLOT_SetRes, &DeviceSetRes);
    set(SLOT_Exit, &DeviceExit);
    set(SLOT_Flush, &DeviceFlush);
    set(SLOT_FlushResource, &DeviceFlushResource);
    set(SLOT_ResourceCached, &DeviceResourceCached);
    set(SLOT_UpdateGamma, &DeviceUpdateGamma);
    set(SLOT_RestoreGamma, &DeviceRestoreGamma);
    set(SLOT_Lock, &DeviceLock);
    set(SLOT_Unlock, &DeviceUnlock);
    set(SLOT_Present, &DevicePresent);
    set(SLOT_ReadPixels, &DeviceReadPixels);
    set(SLOT_SetEmulationMode, &DeviceSetEmulationMode);
    set(SLOT_GetRenderCaps, &DeviceGetRenderCaps);
}

void InternalConstructor(void* X) {
    if (!X) return;
    using Ctor = void* (*)(void*);
    reinterpret_cast<Ctor>(gImports.renderDeviceConstructor)(X);
    auto* self = static_cast<UVulkanRenderDevice*>(X);
    void** primary = gVTable;
    std::memcpy(X, &primary, sizeof(primary));
    self->ExecVTable = gExecVTable;
    self->Device = nullptr;
}

// Called as a UObject member function; there are no extra config properties.
void StaticConstructor(void*) {}

template <typename T>
bool Resolve(T& out, const wchar_t* module, const char* name) {
    out = reinterpret_cast<T>(utvk::platform::FindExport(module, name));
    if (!out) {
        utvk::platform::DebugOut("VulkanDrv: missing engine export:");
        utvk::platform::DebugOut(name);
    }
    return out != nullptr;
}

bool ResolveClass(UClass*& out, const char* name) {
    UClass* (*staticClass)() = nullptr;
    if (!Resolve(staticClass, L"Engine.dll", name)) return false;
    out = staticClass();
    return out != nullptr;
}

bool ResolveImports() {
    constexpr const wchar_t* core = L"Core.dll";
    constexpr const wchar_t* engine = L"Engine.dll";
    urgl_win64::Imports& i = gImports;
    bool ok = true;
    ok &= Resolve(i.uclassConstructor, core,
                  "??0UClass@@QEAA@W4ENativeConstructor@@KKPEAV0@1VFGuid@@PEB_W33KP6AXPEAX@Z"
                  "P8UObject@@EAAXXZ@Z");
    ok &= Resolve(i.objectStaticClass, core, "?StaticClass@UObject@@SAPEAVUClass@@XZ");
    ok &= Resolve(i.staticConfigName, core, "?StaticConfigName@UObject@@SAPEB_WXZ");
    ok &= Resolve(i.log, core, "?GLog@@3PEAVFOutputDevice@@EA");
    ok &= Resolve(i.logf, core, "?Logf@FOutputDevice@@QEAAXPEB_WZZ");
    ok &= Resolve(i.names, core, "?Names@FName@@0V?$TArray@PEAUFNameEntry@@@@A");

    ok &= Resolve(i.renderDeviceStaticClass, engine,
                  "?StaticClass@URenderDevice@@SAPEAVUClass@@XZ");
    ok &= Resolve(i.renderDeviceConstructor, engine, "??0URenderDevice@@QEAA@XZ");
    ok &= Resolve(i.renderDeviceVTable, engine, "??_7URenderDevice@@6BUObject@@@");
    ok &= Resolve(i.renderDeviceExecVTable, engine, "??_7URenderDevice@@6BFExec@@@");

#define URGL_CLASS(field, name) \
    ok &= ResolveClass(i.field, "?StaticClass@" name "@@SAPEAVUClass@@XZ")
    URGL_CLASS(modifier, "UModifier");
    URGL_CLASS(texModifier, "UTexModifier");
    URGL_CLASS(finalBlend, "UFinalBlend");
    URGL_CLASS(colorModifier, "UColorModifier");
    URGL_CLASS(opacityModifier, "UOpacityModifier");
    URGL_CLASS(shader, "UShader");
    URGL_CLASS(combiner, "UCombiner");
    URGL_CLASS(bitmapMaterial, "UBitmapMaterial");
    URGL_CLASS(texture, "UTexture");
    URGL_CLASS(cubemap, "UCubemap");
    URGL_CLASS(constantMaterial, "UConstantMaterial");
    URGL_CLASS(vertexColor, "UVertexColor");
    URGL_CLASS(terrainMaterial, "UTerrainMaterial");
    URGL_CLASS(particleMaterial, "UParticleMaterial");
    URGL_CLASS(projectorMaterial, "UProjectorMaterial");
#undef URGL_CLASS
    return ok;
}

void RegisterClassWithCore() {
    // On MSVC x64, FGuid (16 bytes > 8) passed by value is passed by hidden pointer
    // automatically; StaticConstructor is an 8-byte plain code pointer.
    using UClassCtor = void* (*)(
        void*, INT, DWORD, DWORD, UClass*, UClass*, FGuid, const TCHAR*, const TCHAR*,
        const TCHAR*, DWORD, void (*)(void*), void (*)(void*));
    reinterpret_cast<UClassCtor>(gImports.uclassConstructor)(
        &gClassStorage, 0 /* EC_NativeConstructor */,
        static_cast<DWORD>(sizeof(UVulkanRenderDevice)), 0x4u /* CLASS_Config */,
        gImports.renderDeviceStaticClass(), gImports.objectStaticClass(), FGuid{0, 0, 0, 0},
        L"VulkanRenderDevice", GPackageVulkanDrv, gImports.staticConfigName(),
        0x04084004u /* Public | Standalone | Transient | Native | Marked */,
        &InternalConstructor, &StaticConstructor);
}

} // namespace

bool RegisterVulkanDevice() {
    if (!ResolveImports()) return false;
    BuildVTables();
    RegisterClassWithCore();
    autoclassUVulkanRenderDevice = &gClassStorage;
    return true;
}
