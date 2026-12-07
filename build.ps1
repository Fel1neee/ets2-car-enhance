param(
    [string]$MingwBin = "D:\tools\llvm-mingw-20261117-ucrt-x86_64\bin",
    [string]$GamePluginsDir = "D:\Euro Truck Simulator 2\bin\win_x64\plugins",
    [switch]$ForceRebuild,
    [switch]$NoDeploy
)

$ErrorActionPreference = "Stop"
if (Test-Path $MingwBin) {
    $env:PATH = "$MingwBin;" + $env:PATH
}

$root = $PSScriptRoot
$buildDir = Join-Path $root "build"
if (!(Test-Path $buildDir)) { New-Item -ItemType Directory -Path $buildDir | Out-Null }

$prefixFlag = "-ffile-prefix-map=$root=."
$inc = @(
    $prefixFlag,
    "-I$root\src",
    "-I$root\third_party",
    "-I$root\third_party\scs_sdk\include",
    "-I$root\third_party\minhook-master\include",
    "-I$root\third_party\imgui-master",
    "-I$root\third_party\imgui-master\backends"
)

$imconfig = "$root\third_party\imgui-master\imconfig.h"
$imconfigTime = (Get-Item $imconfig).LastWriteTimeUtc

$objFiles = @()
$mhSrc = @(
    "$root\third_party\minhook-master\src\buffer.c",
    "$root\third_party\minhook-master\src\hook.c",
    "$root\third_party\minhook-master\src\trampoline.c",
    "$root\third_party\minhook-master\src\hde\hde64.c"
)
foreach ($f in $mhSrc) {
    $obj = Join-Path $buildDir ([IO.Path]::GetFileNameWithoutExtension($f) + ".o")
    if ($ForceRebuild -or !(Test-Path $obj)) {
        & gcc -O2 $prefixFlag -I"$root\third_party\minhook-master\include" -c $f -o $obj
        if ($LASTEXITCODE -ne 0) { throw "Failed compiling MinHook: $f" }
    }
    $objFiles += $obj
}

$imguiSrc = @(
    "$root\third_party\imgui-master\imgui.cpp",
    "$root\third_party\imgui-master\imgui_draw.cpp",
    "$root\third_party\imgui-master\imgui_tables.cpp",
    "$root\third_party\imgui-master\imgui_widgets.cpp",
    "$root\third_party\imgui-master\backends\imgui_impl_dx11.cpp",
    "$root\third_party\imgui-master\backends\imgui_impl_win32.cpp"
)
foreach ($f in $imguiSrc) {
    $obj = Join-Path $buildDir ([IO.Path]::GetFileNameWithoutExtension($f) + ".o")
    $stale = $ForceRebuild -or !(Test-Path $obj) -or ((Get-Item $obj).LastWriteTimeUtc -lt $imconfigTime)
    if ($stale) {
        & g++ -std=c++17 -O2 $prefixFlag -I"$root\third_party\imgui-master" -I"$root\third_party\imgui-master\backends" -c $f -o $obj
        if ($LASTEXITCODE -ne 0) { throw "Failed compiling ImGui: $f" }
    }
    $objFiles += $obj
}

$src = @(
    "$root\src\main.cpp",
    "$root\src\dx11_blur.cpp",
    "$root\src\ui_menu.cpp",
    "$root\src\assets_loader.cpp",
    "$root\src\ffb_dinput.cpp",
    "$root\src\wiki_parser.cpp",
    "$root\src\physics_downforce.cpp",
    "$root\src\exports.def"
)
$libs = @("-ld3d11", "-ld3dcompiler", "-ldxgi", "-ldwmapi", "-lwinmm", "-lwinhttp", "-lshell32", "-luser32", "-lgdi32", "-static-libgcc", "-static-libstdc++")
$outDll = Join-Path $buildDir "ets2_car_enhance.dll"

& g++ -std=c++17 -O2 -s -shared @inc @src @objFiles -o $outDll @libs
if ($LASTEXITCODE -ne 0) { throw "Linking ets2_car_enhance.dll failed!" }
Write-Host "Built: $outDll"

if (!$NoDeploy -and (Test-Path $GamePluginsDir)) {
    Copy-Item $outDll (Join-Path $GamePluginsDir "ets2_car_enhance.dll") -Force
    Write-Host "Deployed to: $GamePluginsDir"
}
