@echo off
REM Creates a virtual environment on first run, then starts the hourglass.
REM Usage: run.bat [config.json] [options]   (default config: configs\timer_1min.json)
cd /d "%~dp0"
if not exist .venv\Scripts\python.exe (
  echo Setting up virtual environment (first run only)...
  python -m venv .venv || (echo Python was not found. Install it from python.org and tick "Add to PATH". & exit /b 1)
  .venv\Scripts\python -m pip install --upgrade pip
  .venv\Scripts\pip install -r requirements.txt || exit /b 1
)
if "%~1"=="" (
  .venv\Scripts\python run_hourglass.py configs\timer_1min.json
) else (
  .venv\Scripts\python run_hourglass.py %*
)
