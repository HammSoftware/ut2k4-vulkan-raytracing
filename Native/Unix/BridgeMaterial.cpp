// SPDX-License-Identifier: MPL-2.0
// Adapted from UrGLDrv v0.3.6 by urPackage contributors.
// https://github.com/urpackage-org/UrGLDrv/blob/v0.3.6/src/abi/linux_3374/material_translate.cpp
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
//
// Pin the material translator to the same sources on both platforms.
// Explicit asm labels in the external code are ELF names. Clang does not
// add the Mach-O underscore automatically for explicit asm labels.
#ifdef __APPLE__
#include "../../external/UrGLDrv/src/abi/linux_3374/material_translate.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#define __asm__(name) asm("_" name)
#endif
#include "../../external/UrGLDrv/src/abi/linux_3374/material_translate.cpp"
#ifdef __APPLE__
#undef __asm__
#endif

// VulkanDrv always uses the game's textures. Its native cache owns
// uploads, including material layers and player skins. Model an empty
// UrGL sidecar store so this build needs neither UrGL's zip/INI reader
// nor floating-point std::from_chars (macOS 26+ in libc++).
namespace urgl {
bool SidecarStore::Active() { return false; }
const SidecarLookupResult* SidecarStore::Find(std::uint64_t) const { return nullptr; }
const SidecarLookupResult& SidecarStore::Resolve(std::uint64_t, const std::string&,
                                                  const std::string&, const UploadFn&) {
    static const SidecarLookupResult noOverride{};
    return noOverride;
}
void SidecarStore::Forget(std::uint64_t, bool) {}
void SidecarStore::Clear() {}
}
