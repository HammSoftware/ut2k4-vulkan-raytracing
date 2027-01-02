// SPDX-License-Identifier: MPL-2.0
// Check native registration using the actual game libraries. No display,
// game executable, user settings or renderer initialization are required.
#include <cstdio>
#include <cwchar>
#include <dlfcn.h>
#include "../../external/UrGLDrv/include/ue2_abi_3374_linux.h"

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "Usage: load /path/to/VulkanDrv.so (or .dylib)\n");
        return 2;
    }
    // RTLD_NOW also resolves SDL and material imports that the graphics
    // probe does not use. Keep the module resident until process exit.
    void* driver = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!driver) {
        std::fprintf(stderr, "Driver load failed: %s\n", dlerror());
        return 1;
    }
    auto* package = static_cast<const TCHAR* const*>(dlsym(driver, "GPackageVulkanDrv"));
    auto* registration = static_cast<UClass* const*>(dlsym(driver, "autoclassUVulkanRenderDevice"));
    void* type = dlsym(driver, "_ZN19UVulkanRenderDevice18PrivateStaticClassE");
    void* parent = dlsym(driver, "_ZN13URenderDevice18PrivateStaticClassE");
    if (!package || !*package || std::wcscmp(*package,L"VulkanDrv") ||
        !dlsym(driver, "GLoadedVulkanDrv") || !registration || !type || !parent ||
        *registration != type || ReadOffset<void*>(type,kUClassSuperClassOffset) != parent) {
        std::fputs("Missing package exports or invalid render-device class registration\n", stderr);
        return 1;
    }
    std::puts("VulkanDrv.VulkanRenderDevice registered with Engine.RenderDevice as parent");
    return 0;
}
