#!/usr/bin/env bash
# Tests for scripts/hourglass-idle.sh and install_screensaver.sh using fake programs
# (no display, GPU or root needed).   Usage: tests/scripts/test_linux_scripts.sh
set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
IDLE="$ROOT/scripts/hourglass-idle.sh"
INSTALL="$ROOT/install_screensaver.sh"
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
PASS=0; FAIL=0

check() {  # check "description" expected actual
    if [ "$2" = "$3" ]; then PASS=$((PASS+1)); printf '  ok   %s\n' "$1"
    else FAIL=$((FAIL+1)); printf '  FAIL %s (expected %s, got %s)\n' "$1" "$2" "$3"; fi
}
contains() {  # contains "description" haystack needle
    case "$2" in *"$3"*) PASS=$((PASS+1)); printf '  ok   %s\n' "$1" ;;
        *) FAIL=$((FAIL+1)); printf '  FAIL %s (missing: %s)\n' "$1" "$3" ;; esac
}

# A fake "hourglass" that logs each start.
cat > "$WORK/fake-hourglass" <<'EOS'
#!/usr/bin/env bash
echo "started $*" >> "${FAKE_LOG:?}"
exit "${FAKE_STATUS:-0}"
EOS
chmod +x "$WORK/fake-hourglass"
export FAKE_LOG="$WORK/starts.log"

# Fake idle source: each call prints the next number from a file (the last one repeats).
seq_cmd() { printf 'f=%s; v=$(head -n1 "$f"); if [ "$(wc -l < "$f")" -gt 1 ]; then tail -n +2 "$f" > "$f.t"; mv "$f.t" "$f"; fi; echo "$v"' "$1"; }
starts() { if [ -f "$FAKE_LOG" ]; then wc -l < "$FAKE_LOG" | tr -d ' '; else echo 0; fi; }
run_idle() {  # run_idle "idle values" extra-args...
    local values="$1"; shift
    : > "$FAKE_LOG"; rm -f "$WORK/seq"
    for v in $values; do echo "$v" >> "$WORK/seq"; done
    bash "$IDLE" --program "$WORK/fake-hourglass" --idle-cmd "$(seq_cmd "$WORK/seq")" --poll 1 "$@" >/dev/null 2>&1
}

echo "== hourglass-idle =="
run_idle "0 1000 2000 3000" --delay 10 --max-polls 4;               check "below the delay: not started" 0 "$(starts)"
run_idle "0 9999 10000 20000" --delay 10 --max-polls 4;             check "starts exactly when idle >= delay" 1 "$(starts)"
run_idle "20000 30000 40000 50000" --delay 10 --max-polls 4;        check "still idle after it ended: not restarted in a loop" 1 "$(starts)"
run_idle "20000 30000 100 200 20000 30000" --delay 10 --max-polls 6; check "after user activity it starts a second time" 2 "$(starts)"
run_idle "20000 6000 20000" --delay 10 --max-polls 3;               check "a small dip does not re-arm" 1 "$(starts)"
run_idle "20000" --delay 10 --once --max-polls 50; rc=$?;           check "--once exits" 0 "$rc"; check "--once started once" 1 "$(starts)"
FAKE_STATUS=3 run_idle "20000 30000 40000" --delay 10 --max-polls 3; check "a crashing program is not restarted while idle" 1 "$(starts)"
run_idle "abc 20000" --delay 10 --max-polls 2;                      check "garbage idle value is skipped" 1 "$(starts)"
run_idle "20000" --delay 10 --max-polls 1; grep -q "started --screensaver" "$FAKE_LOG"; check "launched with --screensaver" 0 $?
run_idle "200000" --max-polls 1;                                    check "default delay is 300 s: 200 s is too short" 0 "$(starts)"
run_idle "310000" --max-polls 1;                                    check "default delay is 300 s: 310 s starts" 1 "$(starts)"

echo "== hourglass-idle: argument errors =="
for bad in "--bogus" "--delay" "--delay x" "--delay 0" "--poll 0" "--poll x" "--max-polls x" "--program /nonexistent/hourglass"; do
    # shellcheck disable=SC2086
    bash "$IDLE" $bad --idle-cmd "echo 0" >/dev/null 2>&1; check "rejects: $bad" 1 $?
done
bash "$IDLE" --help | grep -q "hourglass-idle"; check "--help works" 0 $?
mkdir -p "$WORK/sib"; cp "$IDLE" "$WORK/sib/hourglass-idle"; cp "$WORK/fake-hourglass" "$WORK/sib/hourglass"
bash "$WORK/sib/hourglass-idle" --idle-cmd "echo 20000" --delay 10 --max-polls 1 --verbose 2>&1 | grep -q "using custom command"
check "finds a program installed next to it" 0 $?
PATH="$WORK/sib:$PATH" bash "$IDLE" --idle-cmd "echo 0" --delay 5 --max-polls 1; check "finds the program on the PATH" 0 $?

echo "== install_screensaver.sh =="
export HOME="$WORK/home"; mkdir -p "$HOME"; unset XDG_CONFIG_HOME
mkdir -p "$WORK/fakebin"
cat > "$WORK/fakebin/systemctl" <<'EOS'
#!/usr/bin/env bash
echo "systemctl $*" >> "${FAKE_SYSTEMCTL_LOG:?}"
exit 0
EOS
chmod +x "$WORK/fakebin/systemctl"
export FAKE_SYSTEMCTL_LOG="$WORK/systemctl.log"; : > "$FAKE_SYSTEMCTL_LOG"
export PATH="$WORK/fakebin:$PATH"
cp "$WORK/fake-hourglass" "$WORK/hourglass-bin"

out="$(bash "$INSTALL" --binary "$WORK/hourglass-bin" --minutes 7 2>&1)"; rc=$?
check "install succeeds" 0 $rc
[ -x "$HOME/.local/bin/hourglass" ];       check "program installed" 0 $?
[ -x "$HOME/.local/bin/hourglass-idle" ];  check "idle watcher installed" 0 $?
[ -f "$HOME/.config/hourglass/config.json" ]; check "config created" 0 $?
unit="$HOME/.config/systemd/user/hourglass-screensaver.service"
[ -f "$unit" ];                            check "systemd unit written" 0 $?
grep -q -- "--delay 420" "$unit";          check "unit uses 7 minutes = 420 s" 0 $?
grep -q "enable --now hourglass-screensaver.service" "$FAKE_SYSTEMCTL_LOG"; check "service enabled" 0 $?

echo '{"keep": "me"}' > "$HOME/.config/hourglass/config.json"
bash "$INSTALL" --binary "$WORK/hourglass-bin" >/dev/null 2>&1
grep -q '"keep"' "$HOME/.config/hourglass/config.json"; check "reinstall keeps an edited config" 0 $?

bash "$INSTALL" --binary "$WORK/hourglass-bin" --autostart --prefix "$WORK/prefix" >/dev/null 2>&1
[ -f "$HOME/.config/autostart/hourglass-screensaver.desktop" ]; check "--autostart writes a desktop entry" 0 $?
grep -q "$WORK/prefix/bin/hourglass-idle" "$HOME/.config/autostart/hourglass-screensaver.desktop"; check "--prefix is used" 0 $?

out="$(bash "$INSTALL" --binary "$WORK/hourglass-bin" --dry-run --prefix "$WORK/dry" 2>&1)"
contains "--dry-run prints actions" "$out" "[dry-run]"
[ ! -e "$WORK/dry" ];                      check "--dry-run installs nothing" 0 $?

bash "$INSTALL" --uninstall >/dev/null 2>&1; check "uninstall succeeds" 0 $?
[ ! -e "$HOME/.local/bin/hourglass" ] && [ ! -e "$unit" ]; check "uninstall removed program and unit" 0 $?
[ -f "$HOME/.config/hourglass/config.json" ]; check "uninstall keeps the config" 0 $?

for bad in "--bogus" "--minutes" "--minutes 0" "--minutes x" "--binary" "--prefix"; do
    # shellcheck disable=SC2086
    bash "$INSTALL" $bad >/dev/null 2>&1; check "install rejects: $bad" 1 $?
done
bash "$INSTALL" --binary "$WORK/nonexistent" >/dev/null 2>&1; check "missing binary is an error" 1 $?
bash "$INSTALL" --help | grep -q "screensaver"; check "--help works" 0 $?

echo; echo "passed: $PASS   failed: $FAIL"
[ "$FAIL" -eq 0 ]
