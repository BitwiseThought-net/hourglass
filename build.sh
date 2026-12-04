#!/usr/bin/env bash
# Installs everything needed to build Hourglass on Ubuntu/Debian, then builds it.
#   ./build.sh            install prerequisites (asks for sudo), build, run the tests
#   ./build.sh --no-tests skip the test run
#   ./build.sh --no-install   do not touch the system, just build
set -euo pipefail
cd "$(dirname "$0")"

RUN_TESTS=1; INSTALL=1
for a in "$@"; do
  case "$a" in
    --no-tests) RUN_TESTS=0 ;;
    --no-install) INSTALL=0 ;;
    -h|--help) sed -n '2,6p' "$0"; exit 0 ;;
    *) echo "unknown option: $a" >&2; exit 1 ;;
  esac
done

need_pkgs=()
have() { command -v "$1" >/dev/null 2>&1; }
have g++ && have make || need_pkgs+=(build-essential)
have cmake || need_pkgs+=(cmake)
have pkg-config || need_pkgs+=(pkg-config)
pkg-config --exists sdl2 2>/dev/null || need_pkgs+=(libsdl2-dev)
# OpenCL loader: lets the program use a local GPU (it is loaded at run time, so optional).
ls /usr/lib/*/libOpenCL.so.1 /usr/lib/libOpenCL.so.1 >/dev/null 2>&1 || need_pkgs+=(ocl-icd-libopencl1)

if [ ${#need_pkgs[@]} -gt 0 ] && [ "$INSTALL" = 1 ]; then
  if ! have apt-get; then
    echo "This script installs prerequisites with apt-get (Ubuntu/Debian)." >&2
    echo "Please install: ${need_pkgs[*]} (or equivalents) and re-run with --no-install." >&2
    exit 1
  fi
  SUDO=""
  if [ "$(id -u)" -ne 0 ]; then
    have sudo || { echo "Need root or sudo to install: ${need_pkgs[*]}" >&2; exit 1; }
    SUDO="sudo"
  fi
  echo "Installing: ${need_pkgs[*]}"
  $SUDO apt-get update || echo "apt-get update failed; trying the installed package lists"
  $SUDO env DEBIAN_FRONTEND=noninteractive apt-get install -y "${need_pkgs[@]}"
fi

# GPU drivers are vendor specific; point the user at the right one if no GPU is visible.
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j "$(nproc 2>/dev/null || echo 2)"
if [ "$RUN_TESTS" = 1 ]; then ./build/hourglass_tests -q; fi

echo
echo "Built: $(pwd)/build/hourglass"
echo "Run:   ./run.sh [config.json]      GPUs: ./build/hourglass --list-gpus"
