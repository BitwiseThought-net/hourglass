#!/usr/bin/env bash
# Creates a virtual environment on first run, then starts the hourglass.
# Usage: ./run.sh [config.json] [options]      (default config: configs/timer_1min.json)
set -e
cd "$(dirname "$0")"
if [ ! -d .venv ]; then
  echo "Setting up virtual environment (first run only)..."
  python3 -m venv .venv
  .venv/bin/python -m pip install --upgrade pip
  .venv/bin/pip install -r requirements.txt
fi
if [ $# -eq 0 ]; then set -- configs/timer_1min.json; fi
exec .venv/bin/python run_hourglass.py "$@"
