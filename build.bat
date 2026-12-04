@echo off
setlocal EnableExtensions EnableDelayedExpansion
rem Installs everything needed to build Hourglass on Windows 10/11, then builds it.
rem   build.bat            install prerequisites (winget, vcpkg), build, run the tests
rem   build.bat notests    skip the test run
rem First run downloads Visual Studio Build Tools (several GB) and may ask for admin approval.
cd /d "%~dp0"
set RUNTESTS=1
if /i "%1"=="notests" set RUNTESTS=0

where winget >nul 2>&1
if errorlevel 1 (
  echo winget was not found. Install "App Installer" from the Microsoft Store, or install
  echo Visual Studio Build Tools ^(C++ workload^), CMake and Git by hand, then re-run.
  exit /b 1
)

rem ---- Git (needed to fetch vcpkg)
where git >nul 2>&1
if errorlevel 1 (
  echo Installing Git...
  winget install --id Git.Git -e --silent --accept-package-agreements --accept-source-agreements
  set "PATH=%ProgramFiles%\Git\cmd;!PATH!"
)

rem ---- CMake
where cmake >nul 2>&1
if errorlevel 1 (
  echo Installing CMake...
  winget install --id Kitware.CMake -e --silent --accept-package-agreements --accept-source-agreements
  set "PATH=%ProgramFiles%\CMake\bin;!PATH!"
)

rem ---- C++ compiler (Visual Studio Build Tools with the C++ workload)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSPATH="
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if "%VSPATH%"=="" (
  echo Installing Visual Studio Build Tools ^(C++^). This takes a while...
  winget install --id Microsoft.VisualStudio.2022.BuildTools -e --accept-package-agreements --accept-source-agreements --override "--passive --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
  if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
)
if "%VSPATH%"=="" (
  echo Visual Studio Build Tools with the C++ workload is still not found. Install it and re-run.
  exit /b 1
)

where cmake >nul 2>&1
if errorlevel 1 (
  echo cmake is still not on PATH. Open a new Command Prompt and run build.bat again.
  exit /b 1
)

rem ---- SDL2 through vcpkg, kept inside the project folder
set "VCPKG=%~dp0.vcpkg"
if not exist "%VCPKG%\vcpkg.exe" (
  if not exist "%VCPKG%" git clone https://github.com/microsoft/vcpkg "%VCPKG%"
  if errorlevel 1 exit /b 1
  call "%VCPKG%\bootstrap-vcpkg.bat" -disableMetrics
  if errorlevel 1 exit /b 1
)
"%VCPKG%\vcpkg.exe" install sdl2:x64-windows
if errorlevel 1 exit /b 1

rem ---- build (the Visual Studio generator finds the compiler by itself)
set "TOOLCHAIN=-DCMAKE_TOOLCHAIN_FILE=%VCPKG%/scripts/buildsystems/vcpkg.cmake"
if exist build\CMakeCache.txt set "TOOLCHAIN="
cmake -S . -B build -A x64 %TOOLCHAIN% -DHOURGLASS_WITH_SDL=ON
if errorlevel 1 exit /b 1
cmake --build build --config Release --parallel
if errorlevel 1 exit /b 1
if "%RUNTESTS%"=="1" (
  build\Release\hourglass_tests.exe -q
  if errorlevel 1 exit /b 1
)
echo.
echo Built: %~dp0build\Release\hourglass.exe
echo Run:   run.bat [config.json]
rem GPU support needs no install here: the NVIDIA, AMD and Intel drivers include OpenCL.dll.
exit /b 0
