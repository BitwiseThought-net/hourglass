import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_badges as mb  # noqa: E402


class ParseTests(unittest.TestCase):
    def test_summary_line(self):
        self.assertEqual(mb.parse_test_log("x\n210 tests, 62479 checks, 0 failed\n"), (210, 210))
        self.assertEqual(mb.parse_test_log("5 tests, 90 checks, 2 failed"), (3, 5))
        self.assertEqual(mb.parse_test_log("1 test, 3 checks, 0 failed"), (1, 1))

    def test_last_summary_wins(self):
        self.assertEqual(mb.parse_test_log("1 tests, 1 checks, 1 failed\n9 tests, 9 checks, 0 failed"), (9, 9))

    def test_no_summary(self):
        self.assertEqual(mb.parse_test_log("nothing here"), (None, None))
        self.assertEqual(mb.parse_test_log(""), (None, None))

    def test_never_negative(self):
        self.assertEqual(mb.parse_test_log("2 tests, 2 checks, 5 failed"), (0, 2))


class BadgeTests(unittest.TestCase):
    def test_tests_badge(self):
        self.assertIn("210 passed", mb.tests_badge(210, 210))
        self.assertIn(mb.COLORS["green"], mb.tests_badge(210, 210))
        self.assertIn("2 failed", mb.tests_badge(8, 10))
        self.assertIn(mb.COLORS["red"], mb.tests_badge(8, 10))
        for bad in ((None, None), (1, None), (None, 1), (0, 0)):
            self.assertIn("unknown", mb.tests_badge(*bad))

    def test_coverage_badge_rounds_down(self):
        self.assertIn("99.9%", mb.coverage_badge(99.96))
        self.assertIn("99.5%", mb.coverage_badge(99.5))
        self.assertIn("unknown", mb.coverage_badge(None))

    def test_coverage_colors(self):
        self.assertEqual(mb.coverage_color(95), mb.COLORS["green"])
        self.assertEqual(mb.coverage_color(85), mb.COLORS["yellowgreen"])
        self.assertEqual(mb.coverage_color(75), mb.COLORS["yellow"])
        self.assertEqual(mb.coverage_color(55), mb.COLORS["orange"])
        self.assertEqual(mb.coverage_color(10), mb.COLORS["red"])

    def test_ci_badge(self):
        self.assertIn("passing", mb.ci_badge("success"))
        self.assertIn("failing", mb.ci_badge("failure"))
        self.assertIn("cancelled", mb.ci_badge("cancelled"))
        self.assertIn("unknown", mb.ci_badge("skipped"))
        self.assertIn("unknown", mb.ci_badge(None))

    def test_svg_is_escaped_and_well_formed(self):
        svg = mb.render_badge('a"<b', "x&y", "#fff")
        self.assertNotIn('a"<b', svg)
        self.assertIn("&amp;", svg)
        self.assertTrue(svg.startswith("<svg") and svg.rstrip().endswith("</svg>"))


class FileTests(unittest.TestCase):
    def test_readers(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            (d / "c.json").write_text(json.dumps({"line_percent": 98.76}))
            (d / "t.txt").write_text("12 tests, 40 checks, 0 failed\n")
            (d / "bad.json").write_text("{nope")
            self.assertAlmostEqual(mb.read_coverage_percent(d / "c.json"), 98.76)
            self.assertIsNone(mb.read_coverage_percent(d / "bad.json"))
            self.assertIsNone(mb.read_coverage_percent(d / "missing.json"))
            self.assertEqual(mb.read_test_counts(d / "t.txt"), (12, 12))
            self.assertEqual(mb.read_test_counts(d / "missing.txt"), (None, None))

    def test_main_writes_three_badges(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            (d / "c.json").write_text(json.dumps({"line_percent": 99.5}))
            (d / "t.txt").write_text("12 tests, 40 checks, 0 failed\n")
            rc = mb.main(["--test-log", str(d / "t.txt"), "--coverage-json", str(d / "c.json"),
                          "--ci-result", "success", "--out", str(d / "out")])
            self.assertEqual(rc, 0)
            self.assertIn("12 passed", (d / "out" / "tests-badge.svg").read_text())
            self.assertIn("99.5%", (d / "out" / "coverage-badge.svg").read_text())
            self.assertIn("passing", (d / "out" / "ci-badge.svg").read_text())

    def test_main_overrides_and_unknowns(self):
        with tempfile.TemporaryDirectory() as d:
            d = Path(d)
            mb.main(["--tests-passed", "3", "--tests-total", "4", "--coverage-percent", "40", "--out", str(d)])
            self.assertIn("1 failed", (d / "tests-badge.svg").read_text())
            self.assertIn("40.0%", (d / "coverage-badge.svg").read_text())
            self.assertFalse((d / "ci-badge.svg").exists())
            mb.main(["--out", str(d)])
            self.assertIn("unknown", (d / "tests-badge.svg").read_text())
            self.assertIn("unknown", (d / "coverage-badge.svg").read_text())


if __name__ == "__main__":
    unittest.main()
