@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"

set "PY=python"
where python >nul 2>nul
if errorlevel 1 (
  where py >nul 2>nul
  if errorlevel 1 goto nopython
  set "PY=py -3"
)

%PY% -c "import sys; sys.exit(0 if sys.version_info[0] == 3 else 1)" >nul 2>nul
if errorlevel 1 goto nopython

echo Scanning game and Workshop ammunition...
%PY% "%~dp0tools\classify_ammo.py" --apply --game "%~dp0..\.."
if errorlevel 1 goto failed

set "USERCFG=%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\FHB_Ballistics\penetration.ini"
if exist "%USERCFG%" (
  echo Updating user config...
  %PY% "%~dp0tools\classify_ammo.py" --apply --config "%USERCFG%" --game "%~dp0..\.."
  if errorlevel 1 goto failed
)

echo.
echo Done. Fully quit and relaunch the game.
pause
exit /b 0

:nopython
echo.
echo Python 3 was not found on PATH.
echo Install Python 3 and tick "Add Python to PATH", then run this again.
echo.
echo Tip: if Python 3 is installed but this still fails, Windows App Execution Aliases may be intercepting it.
echo Go to Settings ^> Apps ^> Advanced app settings ^> App execution aliases and turn off both Python (default) entries.
pause
exit /b 1

:failed
echo.
echo Scan failed. Check the messages above.
echo.
echo Tip: if Python 3 is installed but Scan_Ammo.bat does nothing, Windows App Execution Aliases may be intercepting it.
echo Go to Settings ^> Apps ^> Advanced app settings ^> App execution aliases and turn off both Python (default) entries.
pause
exit /b 1
