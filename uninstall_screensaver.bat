@echo off
setlocal EnableExtensions
rem Removes the Hourglass screensaver (your config in %APPDATA%\Hourglass is kept).
set "DEST=%LOCALAPPDATA%\Hourglass"
for /f "tokens=2,*" %%a in ('reg query "HKCU\Control Panel\Desktop" /v SCRNSAVE.EXE 2^>nul ^| find "SCRNSAVE.EXE"') do set "CURRENT=%%b"
if /i "%CURRENT%"=="%DEST%\hourglass.scr" (
  reg delete "HKCU\Control Panel\Desktop" /v SCRNSAVE.EXE /f >nul
  reg add "HKCU\Control Panel\Desktop" /v ScreenSaveActive /t REG_SZ /d 0 /f >nul
  RUNDLL32.EXE user32.dll,UpdatePerUserSystemParameters 1, True
  echo Screensaver turned off.
)
if exist "%DEST%" rmdir /s /q "%DEST%"
echo Removed %DEST%. Your config was kept: %APPDATA%\Hourglass\config.json
exit /b 0
