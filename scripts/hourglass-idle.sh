#!/usr/bin/env bash
# hourglass-idle: starts Hourglass as a screensaver after the desktop has been idle for a while.
#
#   hourglass-idle [options]
#
#   --delay SECONDS     idle time before starting (default 300)
#   --program PATH      the hourglass program (default: next to this script, then the PATH)
#   --poll SECONDS      how often to check the idle time (default 2)
#   --idle-cmd COMMAND  custom command that prints the idle time in milliseconds (advanced / testing)
#   --once              exit after the screensaver has been started and has ended once
#   --max-polls N       exit after N checks (testing)
#   --verbose           log what is happening
#   -h, --help          show this help
#
# Idle time comes from GNOME's idle monitor (Ubuntu's default desktop, Wayland and X11) or, failing
# that, from `xprintidle` (X11 on any desktop: sudo apt-get install xprintidle).
# The screensaver ends on any key press, click or mouse movement; the watcher then waits for new
# inactivity before starting it again.
set -euo pipefail

DELAY=300; PROGRAM=""; POLL=2; IDLE_CMD=""; ONCE=0; MAX_POLLS=0; VERBOSE=0

log() { if [ "$VERBOSE" -eq 1 ]; then printf 'hourglass-idle: %s\n' "$*" >&2; fi; }
die() { printf 'hourglass-idle: error: %s\n' "$*" >&2; exit 1; }
is_uint() { case "${1:-}" in ''|*[!0-9]*) return 1 ;; *) return 0 ;; esac; }

while [ $# -gt 0 ]; do
    case "$1" in
        --delay) [ $# -ge 2 ] || die "--delay needs a value"; DELAY="$2"; shift ;;
        --program) [ $# -ge 2 ] || die "--program needs a value"; PROGRAM="$2"; shift ;;
        --poll) [ $# -ge 2 ] || die "--poll needs a value"; POLL="$2"; shift ;;
        --idle-cmd) [ $# -ge 2 ] || die "--idle-cmd needs a value"; IDLE_CMD="$2"; shift ;;
        --max-polls) [ $# -ge 2 ] || die "--max-polls needs a value"; MAX_POLLS="$2"; shift ;;
        --once) ONCE=1 ;;
        --verbose) VERBOSE=1 ;;
        -h|--help) sed -n '2,17p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $1 (try --help)" ;;
    esac
    shift
done

if ! is_uint "$DELAY" || [ "$DELAY" -lt 1 ]; then die "--delay must be a whole number of seconds >= 1"; fi
if ! is_uint "$POLL" || [ "$POLL" -lt 1 ]; then die "--poll must be a whole number of seconds >= 1"; fi
if ! is_uint "$MAX_POLLS"; then die "--max-polls must be a whole number"; fi

if [ -z "$PROGRAM" ]; then
    here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
    if [ -x "$here/hourglass" ]; then PROGRAM="$here/hourglass"
    elif command -v hourglass >/dev/null 2>&1; then PROGRAM="$(command -v hourglass)"
    else die "cannot find the hourglass program (use --program PATH)"; fi
fi
[ -x "$PROGRAM" ] || die "not executable: $PROGRAM"
DELAY_MS=$((DELAY * 1000))

first_number() { grep -oE '[0-9]+' | head -n1; }
gnome_idle() {
    gdbus call --session --dest org.gnome.Mutter.IdleMonitor \
        --object-path /org/gnome/Mutter/IdleMonitor/Core \
        --method org.gnome.Mutter.IdleMonitor.GetIdletime 2>/dev/null | first_number
}

if [ -n "$IDLE_CMD" ]; then
    idle_ms() { bash -c "$IDLE_CMD" 2>/dev/null | first_number; }
    SOURCE="custom command"
elif command -v gdbus >/dev/null 2>&1 && [ -n "$(gnome_idle || true)" ]; then
    idle_ms() { gnome_idle; }
    SOURCE="GNOME idle monitor"
elif command -v xprintidle >/dev/null 2>&1 && [ -n "$(xprintidle 2>/dev/null || true)" ]; then
    idle_ms() { xprintidle 2>/dev/null | first_number; }
    SOURCE="xprintidle"
else
    die "cannot read the idle time. On GNOME (Ubuntu default) 'gdbus' must reach the session bus; on other X11 desktops install xprintidle (sudo apt-get install xprintidle)."
fi
log "using $SOURCE; starting the screensaver after ${DELAY}s idle; program: $PROGRAM"

armed=1     # becomes 0 after the screensaver ran; re-armed once the user has been active again
polls=0
while true; do
    polls=$((polls + 1))
    idle="$(idle_ms || true)"
    if is_uint "$idle"; then
        if [ "$armed" -eq 1 ] && [ "$idle" -ge "$DELAY_MS" ]; then
            log "idle ${idle}ms >= ${DELAY_MS}ms: starting the screensaver"
            status=0
            "$PROGRAM" --screensaver || status=$?
            log "screensaver ended (status $status)"
            armed=0
            if [ "$ONCE" -eq 1 ]; then exit 0; fi
        elif [ "$armed" -eq 0 ] && [ "$idle" -lt $((DELAY_MS / 2)) ]; then
            log "user active again: armed"
            armed=1
        fi
    else
        log "could not read idle time; retrying"
    fi
    if [ "$MAX_POLLS" -gt 0 ] && [ "$polls" -ge "$MAX_POLLS" ]; then exit 0; fi
    sleep "$POLL"
done
