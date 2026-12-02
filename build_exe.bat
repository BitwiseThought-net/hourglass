@echo off
REM Builds a single-file executable with PyInstaller -> dist\hourglass.exe
cd /d "%~dp0"
if not exist .venv\Scripts\python.exe (
  python -m venv .venv || exit /b 1
  .venv\Scripts\python -m pip install --upgrade pip
  .venv\Scripts\pip install -r requirements.txt || exit /b 1
)
.venv\Scripts\pip install pyinstaller || exit /b 1
.venv\Scripts\pyinstaller --onefile --name hourglass --collect-all pygame run_hourglass.py || exit /b 1
echo Built dist\hourglass.exe   (run: dist\hourglass.exe configs\timer_1min.json)
