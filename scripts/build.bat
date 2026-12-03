@echo off
rem Configure and build (Release) into build\, then run the tests.
rem Pass -DCMAKE_TOOLCHAIN_FILE=...vcpkg.cmake as an argument if SDL2 comes from vcpkg.
cd /d "%~dp0\.."
cmake -S . -B build %*
if errorlevel 1 exit /b 1
cmake --build build --config Release
if errorlevel 1 exit /b 1
build\Release\hourglass_tests.exe -q
