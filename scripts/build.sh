#!/usr/bin/env bash
# Configure and build (Release) into ./build, then run the tests.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build build -j
./build/hourglass_tests -q
