# SPDX-License-Identifier: MPL-2.0
param([switch]$VerifyOnly)
$ErrorActionPreference='Stop'
$root=Join-Path $PSScriptRoot '..\external'
function Get-Dependency($url,$path,$sha){
    if (!(Test-Path -LiteralPath $path) -or (Get-FileHash -LiteralPath $path).Hash -ne $sha){
        if($VerifyOnly){throw "Missing or unexpected SDK file $path"}
        $null=New-Item -ItemType Directory -Force -Path (Split-Path $path)
        curl.exe -fsSL --retry 2 -o "$path.part" $url
        if($LASTEXITCODE -or (Get-FileHash -LiteralPath "$path.part").Hash -ne $sha){throw "SDK checksum failed for $url"}
        Move-Item -LiteralPath "$path.part" -Destination $path -Force
    }
}
$amd='https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v1.1.4'
$files=@{
    'ffx-api/include/ffx_api/ffx_api.h'='408b4203545e8299ed188fbb1d9ddfe0932b73ea6e8b14fe10edcf1f45771561'
    'ffx-api/include/ffx_api/ffx_api_types.h'='dee2782813d22047c068e0fb27d1347324f8ce79d280a4672848b3b294cb12fe'
    'ffx-api/include/ffx_api/ffx_framegeneration.h'='344936dccf49267d4421d1d74dc6db617d0a83c5a9f5991841325e812a38f127'
    'ffx-api/include/ffx_api/ffx_upscale.h'='1155bcdcea9c10e6a95507bc9422ca062a853ac84250f0b09a637a66836b3ac1'
    'ffx-api/include/ffx_api/vk/ffx_api_vk.h'='a50a8d5ff5689a10a6ce378f2df5569fd880c89ec46e8356aaf35eb40512edd9'
    'LICENSE.txt'='82cf74fc23885107c7f69249ac3f1dac55898ff68320eb2c753984cae6b2d78a'
    'PrebuiltSignedDLL/amd_fidelityfx_vk.dll'='a1624cc4238fef046f30c4d80ce3f47be63fc5f5373f49e3ee9edb9960f54c78'
}
foreach($entry in $files.GetEnumerator()){
    Get-Dependency "$amd/$($entry.Key)" "$root\FSR\$($entry.Key)" $entry.Value
}
Get-Dependency 'https://github.com/intel/xess/releases/download/v3.0.2/XeSS_SDK_3.0.2.zip' "$root\xess.zip" '88B8A373F30E33F3558A77A93E634F11B8132FC3047EA1A8EDEEAD32B8471990'
if(!$VerifyOnly){
    $null=New-Item -ItemType Directory -Force -Path "$root\XeSS"
    tar.exe xf "$root\xess.zip" -C "$root\XeSS" inc bin/libxess.dll LICENSE.txt third-party-programs.txt
    if($LASTEXITCODE){throw 'XeSS extraction failed'}
}
$intel=@{
    'bin/libxess.dll'='251659dd84a3e84de67c886a4186e01f3eca49b00641906fe38bb6b807e5d5b7'
    'inc/xell/xell.h'='0a65a677001edf473156e6ed1d6cf97150fa12ff9930811bbaf4613b080c11b2'
    'inc/xell/xell_d3d12.h'='e3b07f2f3adc317416a6aaa2343ae9b56c7707a34bb0e56fbefea14463a76bce'
    'inc/xess/xess.h'='98dc435f5aed252d83a161fc1f86223f20c67eb863214fe3b5cb215a3f6e3319'
    'inc/xess/xess_d3d11.h'='f154e48039ee4de4cb1ab94c908eeacfcbcd72ce46c5a44a57ad972b7907d1bb'
    'inc/xess/xess_d3d12.h'='a582a60c3e39ee6fd6aa4871e23082cfb5ec510f98a19fc04acf7a7edb2f6b6c'
    'inc/xess/xess_d3d12_debug.h'='a1c1c2a2f10fa3602fbefbbb89d567c3ce92eaacc13448587b8d9eff1f151f53'
    'inc/xess/xess_debug.h'='067d2ba4cc8380d83b36d4648412cd1f911f7990085b0a063ae5b4adb0cce358'
    'inc/xess/xess_vk.h'='859086df3c531ceccab628b287f69bd9a4528045bcbdd8c639589082dcbf8977'
    'inc/xess/xess_vk_debug.h'='4357d6bf06966682cc9df3c0be5390cad20eaa290165ae2eb017e0e3de5e670c'
    'inc/xess_fg/xefg_swapchain.h'='39f20fc1eef0b5d3fd41e25a2c5c04734d1a2cbdcf3f3da1c86cefef181ce976'
    'inc/xess_fg/xefg_swapchain_d3d12.h'='1aa9a1c31214aaefb2c4ca4fd3bce29a166c8384148466d69f679ea554cf2dbc'
    'inc/xess_fg/xefg_swapchain_debug.h'='3600f2698fc747810948deb6fe568f105a8f40c003c73b6940262ae311f33aeb'
    'LICENSE.txt'='784be42c39a4a4d03cf85d88e15e59d75828fca773ce45b8dbfffbd7eaf208df'
    'third-party-programs.txt'='e8d8899dbfc4de0e8ca25560be9358e03c1405d7c956d20a1838c3c709b9b51c'
}
foreach($entry in $intel.GetEnumerator()){
    if((Get-FileHash -LiteralPath "$root\XeSS\$($entry.Key)").Hash -ne $entry.Value){throw "Unexpected file $($entry.Key)"}
}
