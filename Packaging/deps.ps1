$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$dir=Join-Path $root 'external'
$null=New-Item -ItemType Directory -Force -Path $dir
function Get-HammArchive([string]$url,[string]$file,[string]$digest){
 $path=Join-Path $dir $file
 if(!(Test-Path -LiteralPath $path)){
   curl.exe --fail -L -sS --max-time 150 --retry 2 -o "$path.part" "$url"
   if($LASTEXITCODE){throw "download failed $file"}
   if($digest -and (Get-FileHash -LiteralPath "$path.part").Hash -ne $digest){throw "hash $file"}
   Move-Item -LiteralPath "$path.part" -Destination $path
 }
 $hash=(Get-FileHash -LiteralPath $path).Hash
 if($digest -and $hash -ne $digest){throw "hash mismatch $file"}
 Write-Host "$file $hash"
}
Get-HammArchive 'https://github.com/KhronosGroup/glslang/releases/download/16.7.0/glslang-16.7.0-windows-x86_64-release.zip' 'glslang.zip' '33ac52645145fe2f31f4d7bd451d9b5b8843a38d43efb8945aab49cc9fe28ae1'
Get-HammArchive 'https://codeload.github.com/KhronosGroup/Vulkan-Headers/zip/refs/tags/vulkan-sdk-1.4.357.0' 'headers.zip' 'BC7925A17854A9BAC9433309E8DF88A701EF1D49D2020FFF6DB9407B637EA840'
foreach($file in 'headers.zip','glslang.zip'){
 tar.exe -xf "$dir\$file" -C "$dir"
 if($LASTEXITCODE){throw $file}
}
Get-ChildItem -LiteralPath $dir -Recurse -File|Where-Object Name -Match 'glslang.*exe|vulkan.h$'|Select-Object -ExpandProperty FullName
