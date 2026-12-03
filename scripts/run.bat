@echo off
rem Run the built app: scripts\run.bat configs\timer_1min.json
cd /d "%~dp0\.."
set CFG=%1
if "%CFG%"=="" set CFG=configs\timer_1min.json
build\Release\hourglass.exe -c %CFG%
