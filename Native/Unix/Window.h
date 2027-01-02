// SPDX-License-Identifier: MPL-2.0
#pragma once
#include <cstdint>
// The game already owns SDL3, its video device and the window.
struct SDL_Window;
extern "C" {
#ifdef __APPLE__
    void* SDL_Metal_CreateView(SDL_Window*);
    void* SDL_Metal_GetLayer(void*);
    void SDL_Metal_DestroyView(void*);
#else
    void (*SDL_Vulkan_GetVkGetInstanceProcAddr())();
    const char* const* SDL_Vulkan_GetInstanceExtensions(std::uint32_t*);
    bool SDL_Vulkan_CreateSurface(SDL_Window*,VkInstance,const VkAllocationCallbacks*,VkSurfaceKHR*);
#endif
    bool SDL_GetWindowSizeInPixels(SDL_Window*,int*,int*);
    const char* SDL_GetError();
}
namespace utvk { const char* gameLanguage(); }
