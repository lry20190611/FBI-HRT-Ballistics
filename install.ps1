# Prepares the uploadable mod folder: <game folder>\mods_upload\FBI HRT Ballistics, which is the folder the game lists in its Mods
# menu and uploads from. The Workshop item is the copy the game actually loads, so never keep a second FHB_Ballistics.dll in
# mods_native: a plugin of the same file name loaded from there shadows the Workshop one.
param([string]$BuildDir = '', [string]$GameDir = '')

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not $GameDir) { $GameDir = Split-Path (Split-Path $root -Parent) -Parent }
if (-not $BuildDir) { $BuildDir = Join-Path $GameDir '_fhb_build' }

$dll = Join-Path $BuildDir 'FHB_Ballistics.dll'
if (-not (Test-Path $dll)) { throw 'Build first: .\build.ps1' }

$target = Join-Path $GameDir 'mods_upload\FBI HRT Ballistics'
New-Item -ItemType Directory -Force (Join-Path $target 'native') | Out-Null
New-Item -ItemType Directory -Force (Join-Path $target 'defaults') | Out-Null

Copy-Item (Join-Path $root 'mod.xml.source') (Join-Path $target 'mod.xml') -Force
Copy-Item (Join-Path $root 'README_en.txt') $target -Force
Copy-Item (Join-Path $root 'README_zh.txt') $target -Force
Copy-Item (Join-Path $root 'README.md') $target -Force
Copy-Item (Join-Path $root 'README.zh-CN.md') $target -Force
Copy-Item (Join-Path $root 'defaults\penetration.ini') (Join-Path $target 'defaults') -Force
if (Test-Path (Join-Path $root 'FHB_WallPen_Editor.exe')) { Copy-Item (Join-Path $root 'FHB_WallPen_Editor.exe') $target -Force }
$image = Join-Path $root 'mod_image.jpg'
if (Test-Path $image) { Copy-Item $image $target -Force }
Copy-Item $dll (Join-Path $target 'native\FHB_Ballistics.dll') -Force
$equipment = Join-Path $root 'equipment'
if (Test-Path $equipment) {
    $equipmentTarget = Join-Path $target 'equipment'
    New-Item -ItemType Directory -Force $equipmentTarget | Out-Null
    Copy-Item (Join-Path $equipment '*.xml') $equipmentTarget -Force
}

Write-Host "Prepared $target"
Write-Host "  Enable it in the Mods menu, then use the blue upload arrow."
Write-Host "  Do not copy FHB_Ballistics.dll into mods_native: it would shadow the Workshop copy."
