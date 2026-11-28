@echo off
setlocal
set "QT_BIN=C:\Qt\6.8.3\msvc2022_64\bin"
if not exist "%QT_BIN%\Qt6Widgets.dll" (
    echo Qt 6.8.3 MSVC 2022 x64 was not found in "%QT_BIN%".
    pause
    exit /b 1
)
set "PATH=%QT_BIN%;%PATH%"
start "" "%~dp0telemetry_monitor.exe"
if errorlevel 1 (
    pause
    exit /b 1
)
"%~dp0telemetry_simulator.exe"
