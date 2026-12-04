@echo off
setlocal EnableExtensions
rem Installs Hourglass as your Windows screensaver (current user, no administrator needed).
rem   install_screensaver.bat [minutes]      minutes of inactivity before it starts (default 5)
rem Run build.bat first. The program is copied to %LOCALAPPDATA%\Hourglass, your editable config
rem goes to %APPDATA%\Hourglass\config.json, and the screensaver setting is updated.
cd /d "%~dp0"
set MINUTES=%1
if "%MINUTES%"=="" set MINUTES=5
set /a SECS=%MINUTES%*60 2>nul
if %SECS% LEQ 0 (
  echo Minutes must be a whole number of 1 or more.
  exit /b 1
)
set "SCR=build\Release\hourglass.scr"
if not exist "%SCR%" (
  echo %SCR% not found. Run build.bat first.
  exit /b 1
)
set "DEST=%LOCALAPPDATA%\Hourglass"
set "CFGDIR=%APPDATA%\Hourglass"
if not exist "%DEST%" mkdir "%DEST%"
if not exist "%CFGDIR%" mkdir "%CFGDIR%"

copy /y "%SCR%" "%DEST%\hourglass.scr" >nul
if errorlevel 1 exit /b 1
if exist build\Release\SDL2.dll copy /y build\Release\SDL2.dll "%DEST%\" >nul
if not exist "%CFGDIR%\config.json" (
  copy "config.json" "%CFGDIR%\config.json" >nul
  echo Created %CFGDIR%\config.json
) else (
  echo Keeping your existing %CFGDIR%\config.json
)

reg add "HKCU\Control Panel\Desktop" /v SCRNSAVE.EXE /t REG_SZ /d "%DEST%\hourglass.scr" /f >nul
reg add "HKCU\Control Panel\Desktop" /v ScreenSaveActive /t REG_SZ /d 1 /f >nul
reg add "HKCU\Control Panel\Desktop" /v ScreenSaveTimeOut /t REG_SZ /d %SECS% /f >nul
RUNDLL32.EXE user32.dll,UpdatePerUserSystemParameters 1, True

echo.
echo Installed. The screensaver starts after %MINUTES% minute(s) of inactivity.
echo   Try it now:      "%DEST%\hourglass.scr" /s     (any key or mouse movement ends it)
echo   Edit settings:   %CFGDIR%\config.json   (the Settings button in the screensaver dialog opens it)
echo   Which section:   set "screensaver": "section_name" at the top level of that file
echo   Remove it:       uninstall_screensaver.bat
exit /b 0
