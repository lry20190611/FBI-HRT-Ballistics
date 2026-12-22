# Runs tools\classify_ammo.py with the system Python.
#   .\classify_ammo.ps1              report only (dry run)
#   .\classify_ammo.ps1 -Apply       write the missing ammo + groups to the config
#   .\classify_ammo.ps1 -Apply -Config "C:\...\penetration.ini"
param(
    [switch]$Apply,
    [string]$Config = '',
    [string]$Report = '',
    [string]$Workshop = '',
    [string]$Game = '',
    [string]$AppId = ''
)

$ErrorActionPreference = 'Stop'
$script = Join-Path $PSScriptRoot 'classify_ammo.py'
if (-not (Test-Path $script)) { throw "classify_ammo.py not found next to this script" }

$python = Get-Command python -ErrorAction SilentlyContinue
if (-not $python) { $python = Get-Command py -ErrorAction SilentlyContinue }
if (-not $python) { throw 'Python 3 was not found on PATH (install Python or pass the path to python.exe)' }

$params = @($script)
if ($Config) { $params += @('--config', $Config) }
if ($Report) { $params += @('--report', $Report) }
if ($Workshop) { $params += @('--workshop', $Workshop) }
if ($Game) { $params += @('--game', $Game) }
if ($AppId) { $params += @('--appid', $AppId) }
if ($Apply) { $params += '--apply' } else { $params += '--dry-run' }

& $python.Source @params
exit $LASTEXITCODE
