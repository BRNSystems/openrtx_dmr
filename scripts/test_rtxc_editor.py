# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path


MODULE_PATH = Path(__file__).with_name("rtxc_editor.py")
SPEC = importlib.util.spec_from_file_location("rtxc_editor", MODULE_PATH)
rtxc_editor = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
sys.modules[SPEC.name] = rtxc_editor
SPEC.loader.exec_module(rtxc_editor)


class CodeplugFormatTests(unittest.TestCase):
    def make_codeplug(self):
        doc = rtxc_editor.Codeplug()
        doc.author = "Test author"
        doc.description = "round trip"
        doc.channels = [rtxc_editor.Codeplug.new_channel("Home")]
        doc.contacts = [rtxc_editor.Codeplug.new_contact("Local group", 123456)]
        doc.zones = [rtxc_editor.Zone("Local", [0])]
        return doc

    def test_round_trip_preserves_records_and_zone_members(self):
        doc = self.make_codeplug()
        parsed = rtxc_editor.Codeplug.parse(doc.encode())
        self.assertEqual(parsed.author, "Test author")
        self.assertEqual(rtxc_editor.channel_name(parsed.channels[0]), "Home")
        self.assertEqual(rtxc_editor.contact_name(parsed.contacts[0]), "Local group")
        self.assertEqual(parsed.zones[0].channels, [0])
        self.assertEqual(parsed.encode(), doc.encode())

    def test_rejects_bad_magic_and_out_of_bounds_zone(self):
        payload = bytearray(self.make_codeplug().encode())
        payload[0] = 0
        with self.assertRaises(rtxc_editor.CodeplugError):
            rtxc_editor.Codeplug.parse(bytes(payload))

        payload = bytearray(self.make_codeplug().encode())
        offsets_start = rtxc_editor.HEADER.size + rtxc_editor.CONTACT_SIZE + rtxc_editor.CHANNEL_SIZE
        payload[offsets_start:offsets_start + 4] = (1).to_bytes(4, "little")
        with self.assertRaises(rtxc_editor.CodeplugError):
            rtxc_editor.Codeplug.parse(bytes(payload))

        payload = bytearray(self.make_codeplug().encode())
        offsets_start = rtxc_editor.HEADER.size + rtxc_editor.CONTACT_SIZE + rtxc_editor.CHANNEL_SIZE
        payload[offsets_start:offsets_start + 4] = (0xFFFFFFFF).to_bytes(4, "little")
        with self.assertRaises(rtxc_editor.CodeplugError):
            rtxc_editor.Codeplug.parse(bytes(payload))

    def test_atomic_save_reopens_as_valid_codeplug(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "test.rtxc"
            self.make_codeplug().save_atomic(path)
            self.assertEqual(rtxc_editor.Codeplug.load(path).zones[0].name, "Local")


if __name__ == "__main__":
    unittest.main()
