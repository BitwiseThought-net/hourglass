#!/usr/bin/env python3
"""Make the README status badges (flat, shields.io style SVG) with no network and no packages.

  tests-badge.svg      unit test result, from the last line of `hourglass_tests` ("210 tests, ... 0 failed")
  coverage-badge.svg   line coverage, from the JSON written by `scripts/coverage.sh --json`
  ci-badge.svg         overall workflow result (only when --ci-result is given)

CI runs this after the tests and commits the SVGs to badges/ on main (see .github/workflows/ci.yml).
If an input is missing or unreadable the badge says "unknown" instead of failing the build.

  python3 scripts/make_badges.py --test-log coverage/summary.txt --coverage-json coverage/summary.json --out badges
  python3 scripts/make_badges.py --tests-passed 210 --tests-total 210 --coverage-percent 99.5 --out badges
"""
import argparse
import json
import math
import re
import sys
from pathlib import Path
from xml.sax.saxutils import escape

COLORS = {
    "green": "#4c1",
    "yellowgreen": "#a4a61d",
    "yellow": "#dfb317",
    "orange": "#fe7d37",
    "red": "#e05d44",
    "grey": "#9f9f9f",
}

# The test program ends with: "210 tests, 62479 checks, 0 failed"
TEST_SUMMARY = re.compile(r"(\d+) tests?, (\d+) checks?, (\d+) failed")

CHAR_W = 7.0  # generous width per character (px) at 11px so text never overflows
PAD = 12      # horizontal padding per half


def render_badge(label, value, color):
    """Flat two part badge. Every text has an explicit textLength, so the layout does not depend on
    the fonts of whoever renders it."""
    ll, vl = len(label) * CHAR_W, len(value) * CHAR_W
    lw, vw = int(ll + PAD), int(vl + PAD)
    w = lw + vw
    label, value = escape(label, {'"': "&quot;"}), escape(value, {'"': "&quot;"})
    lx, vx = lw / 2, lw + vw / 2

    def txt(x, y, content, length, extra=""):
        return (f'<text x="{x:.1f}" y="{y}" textLength="{length:.0f}" lengthAdjust="spacingAndGlyphs"{extra}>'
                f"{content}</text>")

    return (
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="20" role="img" aria-label="{label}: {value}">'
        f"<title>{label}: {value}</title>"
        '<linearGradient id="s" x2="0" y2="100%"><stop offset="0" stop-color="#bbb" stop-opacity=".1"/>'
        '<stop offset="1" stop-opacity=".1"/></linearGradient>'
        f'<clipPath id="r"><rect width="{w}" height="20" rx="3" fill="#fff"/></clipPath>'
        f'<g clip-path="url(#r)"><rect width="{lw}" height="20" fill="#555"/>'
        f'<rect x="{lw}" width="{vw}" height="20" fill="{color}"/><rect width="{w}" height="20" fill="url(#s)"/></g>'
        '<g fill="#fff" text-anchor="middle" font-family="Verdana,Geneva,DejaVu Sans,sans-serif" '
        'text-rendering="geometricPrecision" font-size="11">'
        + txt(lx, 15, label, ll, ' fill="#010101" fill-opacity=".3"')
        + txt(lx, 14, label, ll)
        + txt(vx, 15, value, vl, ' fill="#010101" fill-opacity=".3"')
        + txt(vx, 14, value, vl)
        + "</g></svg>\n"
    )


def coverage_color(percent):
    for limit, name in ((90, "green"), (80, "yellowgreen"), (70, "yellow"), (50, "orange")):
        if percent >= limit:
            return COLORS[name]
    return COLORS["red"]


def coverage_badge(percent):
    if percent is None:
        return render_badge("coverage", "unknown", COLORS["grey"])
    shown = math.floor(percent * 10 + 1e-9) / 10  # round DOWN: 99.96% is never shown as 100%
    return render_badge("coverage", f"{shown:.1f}%", coverage_color(percent))


def tests_badge(passed, total):
    if passed is None or total is None or total <= 0:
        return render_badge("tests", "unknown", COLORS["grey"])
    if passed == total:
        return render_badge("tests", f"{passed} passed", COLORS["green"])
    return render_badge("tests", f"{total - passed} failed", COLORS["red"])


def ci_badge(result):
    table = {
        "success": ("passing", COLORS["green"]),
        "failure": ("failing", COLORS["red"]),
        "cancelled": ("cancelled", COLORS["grey"]),
    }
    value, color = table.get(result or "", ("unknown", COLORS["grey"]))
    return render_badge("CI", value, color)


def parse_test_log(text):
    """(passed, total) from the last summary line of the test program, or (None, None)."""
    matches = TEST_SUMMARY.findall(text)
    if not matches:
        return None, None
    total, _checks, failed = (int(x) for x in matches[-1])
    return max(total - failed, 0), total


def read_coverage_percent(path):
    try:
        return float(json.loads(Path(path).read_text(encoding="utf-8"))["line_percent"])
    except (OSError, ValueError, KeyError, TypeError):
        return None


def read_test_counts(path):
    try:
        return parse_test_log(Path(path).read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return None, None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default="badges", help="output directory (default: badges)")
    ap.add_argument("--test-log", help="file containing the output of hourglass_tests")
    ap.add_argument("--coverage-json", help="JSON file from scripts/coverage.sh --json")
    ap.add_argument("--tests-passed", type=int, help="override: number of passing tests")
    ap.add_argument("--tests-total", type=int, help="override: total number of tests")
    ap.add_argument("--coverage-percent", type=float, help="override: line coverage percent")
    ap.add_argument("--ci-result", help="overall workflow result (success|failure|cancelled); also writes ci-badge.svg")
    args = ap.parse_args(argv)

    passed = total = None
    if args.tests_passed is not None and args.tests_total is not None:
        passed, total = args.tests_passed, args.tests_total
    elif args.test_log:
        passed, total = read_test_counts(args.test_log)
    percent = args.coverage_percent
    if percent is None and args.coverage_json:
        percent = read_coverage_percent(args.coverage_json)

    if passed is None:
        print("warning: test result unknown", file=sys.stderr)
    if percent is None:
        print("warning: coverage unknown", file=sys.stderr)

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "coverage-badge.svg").write_text(coverage_badge(percent), encoding="utf-8")
    (out / "tests-badge.svg").write_text(tests_badge(passed, total), encoding="utf-8")
    written = [out / "coverage-badge.svg", out / "tests-badge.svg"]
    if args.ci_result is not None:
        (out / "ci-badge.svg").write_text(ci_badge(args.ci_result), encoding="utf-8")
        written.append(out / "ci-badge.svg")
    print("wrote " + ", ".join(str(w) for w in written))
    return 0


if __name__ == "__main__":
    sys.exit(main())
