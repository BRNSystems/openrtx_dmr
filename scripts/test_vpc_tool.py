#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of vpc_tool.py. Run: python3 scripts/test_vpc_tool.py"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import vpc_tool  # noqa: E402

ENUM = """
enum voicePrompt {
    PROMPT_SILENCE,        //
    PROMPT_0,              // 0
    PROMPT_A = 5,          /* a, */
    NUM_VOICE_PROMPTS,
    __MAX_VP
};
"""

TABLE = """
typedef struct
{
    const char* languageName;
    const char* off;   // comment, const char* fake;
    const char *on;
} stringsTable_t;
"""


class VpcTest(unittest.TestCase):
    def test_round_trip(self):
        clips = [b"\x00" * 23, b"\x01" * 16, b"", b"\x02" * 8]
        self.assertEqual(vpc_tool.read_vpc(vpc_tool.write_vpc(clips)), clips)

    def test_committed_file(self):
        data = (vpc_tool.ROOT / "voiceprompts.vpc").read_bytes()
        self.assertEqual(vpc_tool.write_vpc(vpc_tool.read_vpc(data)), data)

    def test_committed_file_matches_headers(self):
        data = (vpc_tool.ROOT / "voiceprompts.vpc").read_bytes()
        prompts = vpc_tool.prompt_count(vpc_tool.VP_HEADER.read_text())
        fields = vpc_tool.string_fields(vpc_tool.STRINGS_HEADER.read_text())
        self.assertEqual(len(vpc_tool.read_vpc(data)),
                         prompts + len(fields) + 1)

    def test_committed_clips_are_whole_frames(self):
        data = (vpc_tool.ROOT / "voiceprompts.vpc").read_bytes()
        for clip in vpc_tool.read_vpc(data):
            self.assertEqual((len(clip) - vpc_tool.C2_HEADER_SIZE)
                             % vpc_tool.FRAME_BYTES, 0)

    def test_bad_magic(self):
        data = bytearray(vpc_tool.write_vpc([b"\x00" * 8]))
        data[0] = 0
        with self.assertRaises(ValueError):
            vpc_tool.read_vpc(bytes(data))

    def test_too_many_clips(self):
        with self.assertRaises(ValueError):
            vpc_tool.write_vpc([b""] * vpc_tool.TOC_SIZE)

    def test_parse_headers(self):
        self.assertEqual(vpc_tool.prompt_count(ENUM), 3)
        self.assertEqual(vpc_tool.string_fields(TABLE),
                         ["languageName", "off", "on"])
        self.assertEqual(vpc_tool.string_values('.on = "On", .x = "a\\"b",'),
                         {"on": "On", "x": 'a\\"b'})


if __name__ == "__main__":
    unittest.main()
