@echo off
rem Installs the Dzira.vst3 folder next to this file into C:\Program Files\Common Files\VST3,
rem replacing an older Dzira, or Elixir (its earlier name: same plugin, so both must not be installed). Windows asks for permission because that folder is protected.
setlocal

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo Asking Windows for permission to install into the VST3 folder...
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)

set "SRC=%~dp0Dzira.vst3"
set "DEST=%CommonProgramFiles%\VST3"

if not exist "%SRC%" (
    echo Could not find Dzira.vst3 next to this file. Unzip everything first, then run this again.
    pause
    exit /b 1
)

if not exist "%DEST%" mkdir "%DEST%"
if exist "%DEST%\Elixir.vst3" (
    echo Removing Elixir (Dzira's earlier name^)...
    rmdir /s /q "%DEST%\Elixir.vst3"
)
if exist "%DEST%\Dzira.vst3" (
    echo Removing the old Dzira...
    rmdir /s /q "%DEST%\Dzira.vst3"
)

echo Installing Dzira into %DEST% ...
xcopy "%SRC%" "%DEST%\Dzira.vst3\" /e /i /y /q >nul
if %errorlevel% neq 0 (
    echo Something went wrong while copying. Is your DAW still running? Close it and try again.
    pause
    exit /b 1
)

echo.
echo Done. Open your DAW and rescan plugins (in Cubase: Studio ^> VST Plug-in Manager ^> Rescan).
pause
