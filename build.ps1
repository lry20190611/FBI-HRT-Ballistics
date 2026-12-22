# Builds native\FHB_Ballistics.dll (MSVC x64, Ninja). Release is the build for the Workshop.
# The build directory defaults to <game folder>\_fhb_build, which keeps this mod folder free of build output.
param(
    [string]$Config = 'Release',
    [string]$BuildDir = ''
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$gameRoot = Split-Path (Split-Path $root -Parent) -Parent
if (-not $BuildDir) { $BuildDir = Join-Path $gameRoot '_fhb_build' }

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw 'vswhere.exe not found: install Visual Studio 2022 (or its Build Tools) with the C++ workload' }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 build tools not found' }
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
$env:PATH = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer;$env:PATH"
# Ninja reads MSVC's /showIncludes lines to learn header dependencies, and it only recognises the English form. On a
# localized MSVC a header edit would never rebuild the object, so ask for English output.
$env:VSLANG = '1033'

New-Item -ItemType Directory -Force $BuildDir | Out-Null
# Ninja learns header dependencies from MSVC's /showIncludes text, which is localized on some systems; dropping the
# object forces an honest rebuild instead of silently reusing a stale one.
Remove-Item (Join-Path $BuildDir 'CMakeFiles\FHB_Ballistics.dir\plugin.cpp.obj') -Force -ErrorAction SilentlyContinue
cmd /c "`"$vcvars`" >nul && cmake -S `"$root\src`" -B `"$BuildDir`" -G Ninja -DCMAKE_BUILD_TYPE=$Config && cmake --build `"$BuildDir`""
if ($LASTEXITCODE -ne 0) { throw "build failed ($LASTEXITCODE)" }

$dll = Join-Path $BuildDir 'FHB_Ballistics.dll'
if (-not (Test-Path $dll)) { throw "the build produced no DLL: $dll" }
Write-Host "Built $dll"
