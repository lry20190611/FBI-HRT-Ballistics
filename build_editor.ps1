# Builds FHB_WallPen_Editor.exe from editor\Program.cs with the .NET Framework compiler that ships with Windows.
# (C# 5 syntax on purpose: no $"" interpolation, so the in-box csc.exe can build it.)
param([string]$BuildDir = '')

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$gameRoot = Split-Path (Split-Path $root -Parent) -Parent
if (-not $BuildDir) { $BuildDir = Join-Path $gameRoot '_fhb_build' }
New-Item -ItemType Directory -Force $BuildDir | Out-Null

$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (-not (Test-Path $csc)) { throw "The .NET Framework compiler was not found: $csc" }

$out = Join-Path $BuildDir 'FHB_WallPen_Editor.exe'
$source = Join-Path $root 'editor\Program.cs'
& $csc /nologo /target:winexe /platform:x64 /codepage:65001 /optimize+ `
    /r:System.Windows.Forms.dll /r:System.Drawing.dll `
    "/out:$out" $source
if ($LASTEXITCODE -ne 0) { throw "the editor failed to build ($LASTEXITCODE)" }
Write-Host "Built $out"
