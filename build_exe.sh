#!/usr/bin/env bash
# Builds a single-file executable with PyInstaller -> dist/hourglass
set -e
cd "$(dirname "$0")"
[ -d .venv ] || { python3 -m venv .venv; .venv/bin/python -m pip install --upgrade pip; .venv/bin/pip install -r requirements.txt; }
.venv/bin/pip install pyinstaller
.venv/bin/pyinstaller --onefile --name hourglass --collect-all pygame run_hourglass.py
echo "Built dist/hourglass   (run: dist/hourglass configs/timer_1min.json)"
