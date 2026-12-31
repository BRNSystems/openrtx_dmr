#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""The sources of the MD-UV3x0 firmware print no floating point number.

Its printf functions are newlib's integer ones (integer_printf_args in
meson.build), which do not know %f, %e and %g. Print a scaled integer.
"""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCES = (
    "openrtx/src/core",
    "openrtx/src/protocols",
    "openrtx/src/rtx",
    "openrtx/src/ui/default",
    "openrtx/include",
    "platform/drivers",
    "platform/mcu/STM32F4xx",
    "platform/targets/MD-UV3x0",
    "lib/minmea",
)
SUFFIXES = {".c", ".cpp", ".h", ".hpp"}
# Writes a file on the PC, compiled for Linux only
LINUX_ONLY = {"openrtx/src/protocols/M17/Demodulator.cpp"}

TOKEN = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
                   r'|//[^\n]*|/\*.*?\*/', re.S)
FLOAT = re.compile(r"%[-+ 0#]*[0-9*]*(?:\.[0-9*]*)?[lL]?[aAeEfFgG]")


def float_formats(text):
    """The string literals that hold a floating point conversion."""
    found = []
    for token in TOKEN.findall(text):
        # %% prints a percent sign, whatever follows it
        if token[0] == '"' and FLOAT.search(token.replace("%%", "")):
            found.append(token)
    return found


class PrintfFormats(unittest.TestCase):
    def test_finds(self):
        self.assertEqual(float_formats('p("%5.2f"); // "%f"'), ['"%5.2f"'])
        self.assertEqual(float_formats('p("100%% full %d");'), [])

    def test_sources(self):
        count = 0
        for root in SOURCES:
            for path in sorted((ROOT / root).rglob("*")):
                name = str(path.relative_to(ROOT))
                if path.suffix not in SUFFIXES or name in LINUX_ONLY:
                    continue
                count += 1
                text = path.read_text(encoding="utf-8", errors="replace")
                self.assertEqual(float_formats(text), [], name)
        self.assertGreater(count, 300)


if __name__ == "__main__":
    unittest.main()
