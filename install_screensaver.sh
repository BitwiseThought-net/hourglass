#!/usr/bin/env bash
# Installs (or removes) Hourglass as a screensaver on Ubuntu / Debian.
#
#   ./install_screensaver.sh [options]
#
#   --minutes N           start after N minutes of inactivity (default 5)
#   --build               build first if needed (runs ./build.sh --no-tests)
#   --binary PATH         use this hourglass executable (default: build/hourglass)
#   --prefix DIR          install into DIR/bin (default: ~/.local)
#   --no-service          do not start the idle watcher automatically
#   --autostart           start it through a login autostart entry instead of a systemd user service
#   --xscreensaver        also install XScreenSaver hooks (needs root; experimental)
#   --uninstall           remove everything this script installed (your config is kept)
#   --dry-run             only print what would happen
#   -h, --help            show this help
#
# What it does: copies `hourglass` and `hourglass-idle` to DIR/bin, creates
# ~/.config/hourglass/config.json from the project's config.json if it is missing, and starts
# `hourglass-idle` at every login. It runs `hourglass --screensaver` once the desktop has been idle.
# The screensaver uses that config.json like the normal program ("screensaver" names its section).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

MINUTES=5; BUILD=0; BINARY=""; PREFIX="$HOME/.local"; SERVICE=1; AUTOSTART_ONLY=0; XSS=0; UNINSTALL=0; DRY=0
XSS_LIBEXEC="${XSCREENSAVER_LIBEXEC:-/usr/libexec/xscreensaver}"
XSS_CONFIG="${XSCREENSAVER_CONFIG:-/usr/share/xscreensaver/config}"
CONFIG_HOME="${XDG_CONFIG_HOME:-$HOME/.config}"

step() { printf '\n== %s ==\n' "$*"; }
ok()   { printf '  ok: %s\n' "$*"; }
warn() { printf '  warning: %s\n' "$*" >&2; }
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }
have() { command -v "$1" >/dev/null 2>&1; }

while [ $# -gt 0 ]; do
    case "$1" in
        --minutes) [ $# -ge 2 ] || die "--minutes needs a value"; MINUTES="$2"; shift ;;
        --build) BUILD=1 ;;
        --binary) [ $# -ge 2 ] || die "--binary needs a value"; BINARY="$2"; shift ;;
        --prefix) [ $# -ge 2 ] || die "--prefix needs a value"; PREFIX="$2"; shift ;;
        --no-service) SERVICE=0 ;;
        --autostart) AUTOSTART_ONLY=1 ;;
        --xscreensaver) XSS=1 ;;
        --uninstall) UNINSTALL=1 ;;
        --dry-run) DRY=1 ;;
        -h|--help) sed -n '2,18p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown option: $1 (try --help)" ;;
    esac
    shift
done
case "$MINUTES" in ''|*[!0-9]*|0) die "--minutes must be a whole number >= 1" ;; esac
DELAY=$((MINUTES * 60))

BIN_DIR="$PREFIX/bin"
UNIT_DIR="$CONFIG_HOME/systemd/user"
UNIT="$UNIT_DIR/hourglass-screensaver.service"
AUTOSTART="$CONFIG_HOME/autostart/hourglass-screensaver.desktop"
CONFIG="$CONFIG_HOME/hourglass/config.json"

SUDO=""
if [ "$XSS" -eq 1 ] && [ "$(id -u)" -ne 0 ]; then
    have sudo || die "root access is needed for the XScreenSaver hooks but 'sudo' is not installed"
    SUDO="sudo"
fi

act() { if [ "$DRY" -eq 1 ]; then printf '    [dry-run] %s\n' "$*"; else "$@"; fi; }
put() {   # put PATH MODE  (content on stdin; uses sudo for the XScreenSaver folders)
    local path="$1" mode="$2" content
    content="$(cat)"
    if [ "$DRY" -eq 1 ]; then printf '    [dry-run] write %s (mode %s)\n' "$path" "$mode"; return 0; fi
    printf '%s\n' "$content" | $SUDO tee "$path" >/dev/null
    $SUDO chmod "$mode" "$path"
}
systemd_user_ok() { have systemctl && systemctl --user show-environment >/dev/null 2>&1; }

if [ "$UNINSTALL" -eq 1 ]; then
    step "Removing the Hourglass screensaver"
    if systemd_user_ok && [ -f "$UNIT" ]; then
        act systemctl --user disable --now hourglass-screensaver.service || warn "could not stop the service"
    fi
    for f in "$UNIT" "$AUTOSTART" "$BIN_DIR/hourglass-idle" "$BIN_DIR/hourglass"; do
        if [ -e "$f" ]; then act rm -f "$f"; fi
    done
    if systemd_user_ok && [ "$DRY" -eq 0 ]; then systemctl --user daemon-reload || true; fi
    for f in "$XSS_LIBEXEC/hourglass" "$XSS_CONFIG/hourglass.xml"; do
        if [ -e "$f" ]; then act $SUDO rm -f "$f"; fi
    done
    ok "removed. Your config was kept: $CONFIG"
    exit 0
fi

step "Locating the hourglass program"
if [ -z "$BINARY" ]; then BINARY="$ROOT/build/hourglass"; fi
if [ ! -x "$BINARY" ]; then
    if [ "$BUILD" -eq 1 ]; then act bash "$ROOT/build.sh" --no-tests
    else die "$BINARY not found. Build it first (./build.sh) or add --build."; fi
fi
if [ "$DRY" -eq 0 ] && [ ! -x "$BINARY" ]; then die "$BINARY is still missing after building."; fi
ok "$BINARY"

step "Installing into $BIN_DIR"
act mkdir -p "$BIN_DIR"
act install -m 755 "$BINARY" "$BIN_DIR/hourglass"
act install -m 755 "$ROOT/scripts/hourglass-idle.sh" "$BIN_DIR/hourglass-idle"
case ":$PATH:" in *":$BIN_DIR:"*) ;; *) warn "$BIN_DIR is not on your PATH (the service uses full paths, so it still works)" ;; esac

step "Config"
if [ -e "$CONFIG" ]; then
    ok "keeping existing $CONFIG"
else
    act mkdir -p "$(dirname "$CONFIG")"
    act install -m 644 "$ROOT/config.json" "$CONFIG"
    ok "created $CONFIG (edit it; set \"screensaver\": \"<section>\" to pick what the screensaver shows)"
fi

install_autostart() {
    act mkdir -p "$(dirname "$AUTOSTART")"
    put "$AUTOSTART" 644 <<DESKTOPEOF
[Desktop Entry]
Type=Application
Name=Hourglass screensaver
Comment=Starts the Hourglass screensaver after the desktop has been idle
Exec=$BIN_DIR/hourglass-idle --program $BIN_DIR/hourglass --delay $DELAY
Terminal=false
X-GNOME-Autostart-enabled=true
DESKTOPEOF
    ok "autostart entry: $AUTOSTART (takes effect at your next login; to start now run: hourglass-idle &)"
}

if [ "$SERVICE" -eq 0 ]; then
    ok "service skipped (--no-service). Start it by hand with: $BIN_DIR/hourglass-idle --delay $DELAY"
else
    step "Starting the idle watcher at every login (after $MINUTES minute(s) idle)"
    if [ "$AUTOSTART_ONLY" -eq 0 ] && systemd_user_ok; then
        act mkdir -p "$UNIT_DIR"
        put "$UNIT" 644 <<UNITEOF
[Unit]
Description=Hourglass screensaver (starts after the desktop has been idle)
After=graphical-session.target
PartOf=graphical-session.target

[Service]
ExecStart=$BIN_DIR/hourglass-idle --program $BIN_DIR/hourglass --delay $DELAY
Restart=on-failure
RestartSec=5

[Install]
WantedBy=graphical-session.target
UNITEOF
        if act systemctl --user daemon-reload && act systemctl --user enable --now hourglass-screensaver.service; then
            ok "systemd user service: hourglass-screensaver.service (status: systemctl --user status hourglass-screensaver)"
        else
            warn "could not enable the systemd user service; using a login autostart entry instead"
            act rm -f "$UNIT"
            install_autostart
        fi
    else
        if [ "$AUTOSTART_ONLY" -eq 1 ]; then ok "using an autostart entry (--autostart)"
        else warn "systemd user services are not available here; using a login autostart entry instead"; fi
        install_autostart
    fi
fi

if [ "$XSS" -eq 1 ]; then
    step "XScreenSaver hooks (experimental)"
    [ -d "$XSS_LIBEXEC" ] || die "$XSS_LIBEXEC not found: install XScreenSaver first (sudo apt-get install xscreensaver)"
    [ -d "$XSS_CONFIG" ] || die "$XSS_CONFIG not found: is XScreenSaver installed?"
    put "$XSS_LIBEXEC/hourglass" 755 <<WRAPEOF
#!/bin/sh
# XScreenSaver names the window to draw into in \$XSCREENSAVER_WINDOW; hourglass picks that up itself.
exec "$BIN_DIR/hourglass" --screensaver "\$@"
WRAPEOF
    put "$XSS_CONFIG/hourglass.xml" 644 <<XMLEOF
<?xml version="1.0" encoding="UTF-8"?>
<screensaver name="hourglass" _label="Hourglass">
  <command arg="-root"/>
  <_description>
A 2D hourglass with simulated sand. Edit ~/.config/hourglass/config.json to change it.
  </_description>
</screensaver>
XMLEOF
    ok "installed $XSS_LIBEXEC/hourglass and $XSS_CONFIG/hourglass.xml"
    warn "XScreenSaver must also list the program: add 'hourglass -root' to the programs list (see the README)"
fi

printf '\nDone. Test it now:  %s/hourglass --screensaver   (any key or mouse movement ends it)\n' "$BIN_DIR"
printf 'GNOME note: set Settings > Power > Screen Blank to a longer time than %s minute(s).\n' "$MINUTES"
