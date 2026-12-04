#!/usr/bin/env bash
# Runs the built program with config.json (builds first if needed).
#   ./run.sh                  run the section named by "active" in config.json
#   ./run.sh wet_sand         run another section
#   ./run.sh other.json       use another config file
#   ./run.sh wet_sand --gpu off --set display.fullscreen=true   (extra options are passed on)
cd "$(dirname "$0")"
if [ ! -x build/hourglass ]; then
  echo "Not built yet; running build.sh first."
  bash ./build.sh --no-tests || exit $?
fi
cfg="config.json"; profile=()
if [ $# -gt 0 ] && [ "${1#-}" = "$1" ]; then
  case "$1" in
    *.json) cfg="$1" ;;
    *) profile=(-p "$1") ;;
  esac
  shift
fi
exec ./build/hourglass -c "$cfg" "${profile[@]}" "$@"
