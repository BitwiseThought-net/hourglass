@echo off
setlocal EnableExtensions
rem Runs the built program with config.json (builds first if needed).
rem   run.bat                   run the section named by "active" in config.json
rem   run.bat wet_sand          run another section
rem   run.bat other.json        use another config file
rem   run.bat wet_sand --gpu off --set display.fullscreen=true   (extra options are passed on)
cd /d "%~dp0"
if not exist build\Release\hourglass.exe goto build
:ready
set "CFG=config.json"
set "PROFILE="
set "FIRST=%~1"
if "%FIRST%"=="" goto run
if "%FIRST:~0,1%"=="-" goto run
shift
if /i "%FIRST:~-5%"==".json" goto isfile
set "PROFILE=-p %FIRST%"
goto run
:isfile
set "CFG=%FIRST%"
:run
build\Release\hourglass.exe -c "%CFG%" %PROFILE% %1 %2 %3 %4 %5 %6 %7 %8 %9
exit /b %errorlevel%
:build
echo Not built yet; running build.bat first.
call build.bat notests
if errorlevel 1 exit /b 1
goto ready
