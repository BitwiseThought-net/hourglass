#!/usr/bin/env bash
# Line coverage of the code in src/ using gcov (GCC).
#
#   scripts/coverage.sh                    build with coverage, run the tests, print a table
#   scripts/coverage.sh --fail-under 98    exit 1 when total coverage is below 98 percent
#   scripts/coverage.sh --missing          also list the uncovered line numbers of every file
#   scripts/coverage.sh --json FILE        also write {"line_percent": N} (used for the README badge)
#
# Lines that gcov marks as reachable only through exception unwinding ("=====") are not counted,
# and neither are lines carrying the comment "unreachable" (the return after an exhaustive switch)
# or "coverage-exempt" (a line that starts a real external program).
#
# src/app/sdl_platform.cpp is left out of the totals: it is the thin layer that talks to SDL2
# and a real window, which needs a display.  Everything else is counted.
set -euo pipefail

fail_under=""
missing=0
json_out=""
while [ $# -gt 0 ]; do
  case "$1" in
    --fail-under) fail_under="$2"; shift 2 ;;
    --missing) missing=1; shift ;;
    --json) json_out="$2"; shift 2 ;;
    -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
    *) echo "unknown option $1" >&2; exit 2 ;;
  esac
done

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build-cov"

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Debug -DHOURGLASS_COVERAGE=ON \
      -DHOURGLASS_BUILD_TESTS=ON -DHOURGLASS_WITH_SDL=OFF > /dev/null
cmake --build "$build" -j"$(nproc 2>/dev/null || echo 4)" > /dev/null
find "$build" -name '*.gcda' -delete
"$build/hourglass_tests" -q

out="$build/gcov_out"
rm -rf "$out"
mkdir -p "$out"
# One directory per object file, so that a header shared by several translation units keeps the
# report of each of them (they are merged below).
i=0
find "$build" -name '*.gcda' | while read -r gcda; do
  i=$((i + 1))
  mkdir -p "$out/$i"
  (cd "$out/$i" && gcov -p -o "$(dirname "$gcda")" "$gcda" > /dev/null 2>&1 || true)
done

# Merge every .gcov file: a line counts as executed when any translation unit executed it.
awk -v root="$root" -v show_missing="$missing" '
  FNR == 1 { src = "" }
  /^ *-: *0:Source:/ { src = substr($0, index($0, "Source:") + 7); next }
  src == "" { next }
  {
    split($0, f, ":")
    cnt = f[1]; gsub(/ /, "", cnt)
    ln = f[2] + 0
    if (ln == 0 || cnt == "-" || cnt == "=====") next
    if ($0 ~ /unreachable|coverage-exempt/) next
    key = src SUBSEP ln
    seen[key] = 1
    files[src] = 1
    if (cnt != "#####" && cnt != "=====") hit[key] = 1
  }
  END {
    for (k in seen) {
      split(k, p, SUBSEP)
      s = p[1]
      total[s]++
      if (k in hit) covered[s]++
      else miss[s] = miss[s] " " p[2]
    }
    n = 0
    for (s in files) {
      rel = s
      sub(root "/", "", rel)
      if (rel !~ /^src\//) continue
      if (rel == "src/app/sdl_platform.cpp") continue
      names[++n] = rel; srcs[rel] = s
    }
    # simple sort
    for (i = 1; i <= n; i++) for (j = i + 1; j <= n; j++) if (names[j] < names[i]) { t = names[i]; names[i] = names[j]; names[j] = t }
    printf "\n%-34s %7s %7s %8s\n", "file", "lines", "hit", "percent"
    gt = 0; gc = 0
    for (i = 1; i <= n; i++) {
      s = srcs[names[i]]
      t = total[s] + 0; c = covered[s] + 0
      gt += t; gc += c
      printf "%-34s %7d %7d %7.1f%%\n", names[i], t, c, t ? 100.0 * c / t : 100.0
      if (show_missing && c < t) {
        m = miss[s]
        # sort numerically
        cmd = "printf %s \"" m "\" | tr \" \" \"\\n\" | sort -n | tr \"\\n\" \" \""
        cmd | getline sorted; close(cmd)
        printf "    missing:%s\n", sorted
      }
    }
    printf "%-34s %7d %7d %7.1f%%\n", "TOTAL", gt, gc, gt ? 100.0 * gc / gt : 100.0
    printf "TOTAL_PERCENT=%.2f\n", gt ? 100.0 * gc / gt : 100.0 > "/dev/stderr"
  }
 ' $(find "$out" -name '*.gcov') 2> "$out/total.txt"

pct="$(sed -n 's/^TOTAL_PERCENT=//p' "$out/total.txt")"
if [ -n "$json_out" ]; then
  mkdir -p "$(dirname "$json_out")"
  printf '{"line_percent": %s}\n' "$pct" > "$json_out"
fi
if [ -n "$fail_under" ]; then
  if awk -v a="$pct" -v b="$fail_under" 'BEGIN { exit !(a + 0 < b + 0) }'; then
    echo "coverage $pct% is below the required $fail_under%" >&2
    exit 1
  fi
  echo "coverage $pct% meets the required $fail_under%"
fi
