#!/usr/bin/env python3
"""Launcher so you can run:  python run_hourglass.py configs/timer_1min.json"""
import sys

from hourglass.app import main

if __name__ == "__main__":
    sys.exit(main())
