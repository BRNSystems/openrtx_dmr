#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of the rtxctl command files. Run: python3 scripts/test_rtxctl_script.py"""

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtxctl  # noqa: E402
import rtxctl_script as rs  # noqa: E402


class Fake:
    """Records commands; commands whose first word is in fail raise."""

    def __init__(self, fail=()):
        self.fail = set(fail)
        self.calls = []
        self.sleeps = []
        self.printed = []

    def run(self, argv):
        self.calls.append(" ".join(argv))
        if argv[0] in self.fail:
            raise rs.CommandFailed(f"{argv[0]} failed")

    def go(self, text, keep_going=False):
        return rs.execute(rs.parse(text, "t.txt"), self.run, "t.txt",
                          keep_going, sleep=self.sleeps.append,
                          echo=self.printed.append)


class TestParse(unittest.TestCase):
    def test_skips_comments_and_blanks(self):
        tree = rs.parse("# c\n\n  mode fm\nrec start --mic\n")
        self.assertEqual([s.argv for s in tree],
                         [["mode", "fm"], ["rec", "start", "--mic"]])
        self.assertEqual([s.line for s in tree], [3, 4])

    def test_quotes(self):
        tree = rs.parse('sms 2308094 "hello there"')
        self.assertEqual(tree[0].argv, ["sms", "2308094", "hello there"])

    def test_nesting(self):
        tree = rs.parse("LOOP 2\nIF ping\nLOOP 3\nstatus\nEND\nELSE\n"
                        "ECHO no\nEND\nEND\n")
        loop = tree[0]
        self.assertIsInstance(loop, rs.Loop)
        cond = loop.body[0]
        self.assertIsInstance(cond, rs.If)
        self.assertEqual(cond.argv, ["ping"])
        self.assertEqual(cond.then[0].count, 3)
        self.assertIsInstance(cond.other[0], rs.Echo)

    def test_errors_carry_line(self):
        cases = {
            "status\nEND\n": 2,
            "ping\nLOOP x\n": 2,
            "LOOP 2\nstatus\n": 1,
            "ELSE\n": 1,
            "IF ping\nELSE\nELSE\nEND\n": 3,
            "\n\nDELAY\n": 3,
            "DELAY -1\n": 1,
            'ECHO "open\n': 1,
            "IF\n": 1,
        }
        for text, line in cases.items():
            with self.subTest(text=text):
                with self.assertRaises(rs.ScriptError) as ctx:
                    rs.parse(text, "t.txt")
                self.assertEqual(ctx.exception.line, line)
                self.assertTrue(str(ctx.exception).startswith(f"t.txt:{line}:"))


class TestExecute(unittest.TestCase):
    def test_commands_in_order(self):
        f = Fake()
        self.assertEqual(f.go("mode fm\nfreq 433.450\n"), 0)
        self.assertEqual(f.calls, ["mode fm", "freq 433.450"])

    def test_loop_counts(self):
        f = Fake()
        f.go("LOOP 3\na\nLOOP 2\nb\nEND\nEND\nLOOP 0\nc\nEND\n")
        self.assertEqual(f.calls.count("a"), 3)
        self.assertEqual(f.calls.count("b"), 6)
        self.assertNotIn("c", f.calls)

    def test_if_else(self):
        text = "IF ping\nECHO yes\nELSE\nECHO no\nEND\n"
        f = Fake()
        f.go(text)
        self.assertEqual(f.printed, ["yes"])
        f = Fake(fail=["ping"])
        self.assertEqual(f.go(text), 0)
        self.assertEqual(f.printed, ["no"])

    def test_if_without_else(self):
        f = Fake(fail=["ping"])
        f.go("IF ping\nstatus\nEND\nmemory\n")
        self.assertEqual(f.calls, ["ping", "memory"])

    def test_delay(self):
        f = Fake()
        f.go("DELAY 5\nLOOP 2\nDELAY 0.25\nEND\n")
        self.assertEqual(f.sleeps, [5.0, 0.25, 0.25])

    def test_stop(self):
        f = Fake()
        f.go("a\nLOOP 5\nb\nSTOP\nEND\nc\n")
        self.assertEqual(f.calls, ["a", "b"])

    def test_failure_stops_with_line(self):
        f = Fake(fail=["bad"])
        with self.assertRaises(rs.ScriptError) as ctx:
            f.go("a\n# x\nbad one\nc\n")
        self.assertEqual(ctx.exception.line, 3)
        self.assertIn("t.txt:3: bad failed", str(ctx.exception))
        self.assertEqual(f.calls, ["a", "bad one"])

    def test_keep_going(self):
        f = Fake(fail=["bad"])
        self.assertEqual(f.go("bad\nc\nbad\n", keep_going=True), 2)
        self.assertEqual(f.calls, ["bad", "c", "bad"])
        self.assertEqual(f.printed, ["t.txt:1: bad failed",
                                     "t.txt:3: bad failed"])


class TestRtxctlRun(unittest.TestCase):
    def run_file(self, text, *extra):
        with tempfile.NamedTemporaryFile("w", suffix=".txt",
                                         delete=False) as fh:
            fh.write(text)
        args = rtxctl.build_parser().parse_args(["run", fh.name, *extra])
        try:
            args.func(None, args)
        finally:
            Path(fh.name).unlink()
        return fh.name

    def test_bad_command_reports_line(self):
        with self.assertRaises(rtxctl.LinkError) as ctx:
            self.run_file("ECHO hi\nno-such-command\n")
        self.assertRegex(str(ctx.exception), r":2: bad command")

    def test_syntax_error_before_running(self):
        with self.assertRaises(rtxctl.LinkError) as ctx:
            self.run_file("ECHO hi\nLOOP 2\n")
        self.assertRegex(str(ctx.exception), r":2: no END")

    def test_example_parses(self):
        path = Path(__file__).resolve().parent / "examples/rtxctl/memo_test.txt"
        rs.parse(path.read_text(encoding="utf-8"), str(path))


if __name__ == "__main__":
    unittest.main()
