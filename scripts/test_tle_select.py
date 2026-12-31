#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Tests of tle_select.py: python3 scripts/test_tle_select.py
import unittest

import tle_select


def line(text):
    text = text.ljust(68)
    total = sum(int(c) if c.isdigit() else c == "-" for c in text)
    return text + str(total % 10)


ISS_1 = line("1 25544U 98067A   26364.51782528  .00016717  00000-0"
             "  30375-3 0  999")
ISS_2 = line("2 25544  51.6416 247.4627 0006703 130.5360 325.0288"
             " 15.49815308    0")
HIGH_1 = ISS_1.replace("25544", "43700")
HIGH_1 = line(HIGH_1[:68])
HIGH_2 = line("2 43700   0.0100 247.4627 0002003 130.5360 325.0288"
              "  1.00270000    0")


class TleSelect(unittest.TestCase):
    def test_parse(self):
        sats, bad = tle_select.parse(
            f"0 ISS (ZARYA)   \r\n{ISS_1}\r\n{ISS_2}\r\n"
            f"{HIGH_1}\n{HIGH_2}\nBAD\n{ISS_1}\n{ISS_2[:68]}x\n")
        self.assertEqual(bad, 1)
        self.assertEqual([s[0] for s in sats], ["ISS (ZARYA)", "43700"])

    def test_choice(self):
        sat = ("ISS (ZARYA)", ISS_1, ISS_2)
        self.assertTrue(tle_select.wanted(sat, ["iss"]))
        self.assertTrue(tle_select.wanted(sat, ["AO-7", "25544"]))
        self.assertFalse(tle_select.wanted(sat, ["2554"]))
        self.assertFalse(tle_select.deep_space(sat))
        self.assertTrue(tle_select.deep_space(("QO", HIGH_1, HIGH_2)))


if __name__ == "__main__":
    unittest.main()
