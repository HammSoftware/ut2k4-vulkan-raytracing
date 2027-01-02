# Vulkan for UT2K4

Developed by [Hamm Software](https://www.hamm-software.com).

## Project source code

SPDX-License-Identifier: MPL-2.0

This Source Code Form is subject to the terms of the Mozilla Public
License, v. 2.0. If a copy of the MPL was not distributed with this
file, You can obtain one at https://mozilla.org/MPL/2.0/.

This notice applies to the project's own renderer, shaders, game menu,
launcher, installer, test tools and build scripts. See [LICENSE](LICENSE).
The portable distribution includes the corresponding sources in
`Driver/Bridge-source.zip`. Separate terms for third-party components
and game content are listed below.

## MoltenVK (macOS package)

The macOS archive includes the public API build of [MoltenVK 1.4.2](https://github.com/KhronosGroup/MoltenVK/releases/tag/v1.4.2) under the Apache License 2.0. See MoltenVK-LICENSE.txt in the macOS ZIP. The Linux and macOS drivers use the SDL3 libraries already supplied with OldUnreal. The Windows SDK runtimes described below ship only in the Windows package.

## UrGLDrv

The Windows, Linux and macOS bridges adapt the work of the [UrGLDrv contributors](https://github.com/urpackage-org/UrGLDrv)
at revision `6ac91d4715c2ff626f9e778af816163732edaef0` under MPL 2.0.
The archive includes the relevant original source files under
`external/UrGLDrv` and the Vulkan adaptation under `Native/Bridge`.
The original license is also included as `Driver/UrGLDrv-LICENSE.txt`.

## AMD FidelityFX and Intel XeSS

The optional Scaling folder contains the unmodified Vulkan runtime from the [AMD FidelityFX SDK 1.1.4](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/tree/v1.1.4) and the unmodified [Intel XeSS SDK 3.0.2](https://github.com/intel/xess/releases/tag/v3.0.2) runtime.

- AMD FidelityFX is distributed under the MIT license. See AMD-FSR-LICENSE.txt in the distribution.
- Intel XeSS is distributed under the Intel Simplified Software License. See Intel-XeSS-LICENSE.txt and Intel-XeSS-Third-Party.txt in the distribution.

The installer copies the notices with the libraries. The source archive includes a checksum-pinned dependency fetcher.

## NVIDIA DLSS and NGX

The renderer integrates NVIDIA DLSS Super Resolution, DLAA and Frame Generation through NVIDIA NGX.
NVIDIA's SDK libraries and runtime remain subject to the NVIDIA RTX SDKs
License. See `DLSS/LICENSE.txt` in the distribution or
`external/DLSS/LICENSE.txt` in a configured build tree. NVIDIA retains
the rights to its SDK, libraries and trademarks.

## Game and toolchain

Unreal Tournament 2004 and its assets belong to their respective rights
holders. A separate game installation is required. The source license
does not grant rights to the game, its content, third-party SDKs or
trademarks. The Vulkan loader, Vulkan SDK build tools, Windows SDK and
Microsoft compiler are external dependencies with their own terms.
