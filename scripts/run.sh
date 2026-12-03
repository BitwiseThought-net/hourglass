#!/usr/bin/env bash
# Run the built app: scripts/run.sh configs/timer_1min.json
cd "$(dirname "$0")/.."
exec ./build/hourglass -c "${1:-configs/timer_1min.json}" "${@:2}"
