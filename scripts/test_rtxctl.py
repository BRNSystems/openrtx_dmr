#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of rtxctl.py that need no radio. Run: python3 scripts/test_rtxctl.py

The frame vectors are also in tests/unit/hostlink_frame.cpp, which checks the
radio's side of the framing against them.
"""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtxctl  # noqa: E402

PING_FRAME = "01012310"
PING_SLIP = "c001012310c0"
ESCAPE_FRAME = "1107c0db00100c"
ESCAPE_SLIP = "c01107dbdcdbdd00100cc0"


class Framing(unittest.TestCase):
    def test_crc_check_value(self):
        self.assertEqual(rtxctl.crc16(b"123456789"), 0x31C3)

    def test_frames_match_radio(self):
        self.assertEqual(rtxctl.build_frame(0x01, 0x01, b"").hex(),
                         PING_FRAME)
        self.assertEqual(rtxctl.build_frame(0x11, 0x07,
                                            bytes([0xC0, 0xDB, 0x00])).hex(),
                         ESCAPE_FRAME)

    def test_slip_matches_radio(self):
        self.assertEqual(rtxctl.slip_encode(bytes.fromhex(PING_FRAME)).hex(),
                         PING_SLIP)
        self.assertEqual(
            rtxctl.slip_encode(bytes.fromhex(ESCAPE_FRAME)).hex(),
            ESCAPE_SLIP)

    def test_decoder_skips_noise(self):
        dec = rtxctl.SlipDecoder()
        frames = dec.feed(b"debug text\xc0" + bytes.fromhex(ESCAPE_SLIP))
        self.assertEqual(frames[-1], bytes.fromhex(ESCAPE_FRAME))
        self.assertEqual(rtxctl.parse_frame(frames[-1]),
                         (0x11, 0x07, bytes([0xC0, 0xDB, 0x00])))

    def test_debug_text_between_frames(self):
        # As the radio sends them: printf text, each write ending with END
        stream = b"dmr: rx 3 bursts\r\n\xc0" + bytes.fromhex(PING_SLIP) \
            + b"stats ok\r\n\xc0" + bytes.fromhex(ESCAPE_SLIP)
        dec = rtxctl.SlipDecoder()
        frames, texts = rtxctl.split_stream(dec, stream[:7])
        self.assertEqual((frames, texts), ([], []))
        frames, texts = rtxctl.split_stream(dec, stream[7:])
        self.assertEqual(texts, [b"dmr: rx 3 bursts\r\n", b"stats ok\r\n"])
        self.assertEqual([f[0] for f in frames], [0x01, 0x11])

    def test_bad_crc_rejected(self):
        frame = bytearray(bytes.fromhex(PING_FRAME))
        frame[-1] ^= 1
        self.assertIsNone(rtxctl.parse_frame(bytes(frame)))


class Screen(unittest.TestCase):
    def test_rle_rows(self):
        white, red = 0xFFFF, 0xF800
        rows = bytes([100]) + struct.pack("<H", white) \
            + bytes([60]) + struct.pack("<H", red)
        rows += bytes([160]) + struct.pack("<H", red)
        payload = struct.pack("<BHHHB", rtxctl.SCREEN_RGB565_RLE, 160, 128,
                              10, 2) + rows
        decoded = list(rtxctl.decode_screen_rows(payload))
        self.assertEqual([y for y, _f, _p in decoded], [10, 11])
        self.assertEqual(decoded[0][2], [white] * 100 + [red] * 60)
        self.assertEqual(decoded[1][2], [red] * 160)
        self.assertEqual(rtxctl.rgb565_to_hex(red), "#ff0000")
        self.assertEqual(rtxctl.rgb565_to_hex(white), "#ffffff")

    def test_bw_rows(self):
        payload = struct.pack("<BHHHB", rtxctl.SCREEN_BW, 16, 8, 0, 1) \
            + bytes([0x01, 0x80])
        (_y, _fmt, pixels), = rtxctl.decode_screen_rows(payload)
        self.assertEqual(pixels, [1] + [0] * 14 + [1])


class IpOverDmr(unittest.TestCase):
    def test_radio_addresses(self):
        header = bytearray(20)
        header[0] = 0x45
        header[16:20] = bytes([12, 0x23, 0x37, 0xFC])
        self.assertEqual(rtxctl.ip_to_dmr_id(bytes(header)), 2308092)
        header[16] = 10
        self.assertIsNone(rtxctl.ip_to_dmr_id(bytes(header)))


class FakeNorRadio:
    """The NVM commands over a NOR flash: an erase sets a sector to 0xFF, a
    write can only clear bits. Area 0 is the flash, area 1 read only."""

    SECTOR = 4096

    def __init__(self, size: int = 4 * SECTOR) -> None:
        self.flash = bytearray(b"\xff" * size)
        self.calib = bytes(range(256))
        self.erases = 0
        self.writes = 0

    def command(self, cmd, payload=b"", timeout=0.5):
        if cmd == rtxctl.CMD_NVM_INFO:
            areas = [(len(self.flash), self.SECTOR,
                      rtxctl.NVM_WRITE | rtxctl.NVM_ERASE, b"External flash"),
                     (len(self.calib), 0, 0, b"Cal. data 1")]
            if payload[0] >= len(areas):
                raise rtxctl.LinkError("no area", -rtxctl.ENOENT)
            size, erase, flags, name = areas[payload[0]]
            return struct.pack("<IIB", size, erase, flags) + name
        area, offset = struct.unpack("<BI", payload[:5])
        mem = self.flash if area == 0 else self.calib
        if cmd == rtxctl.CMD_NVM_READ:
            (count,) = struct.unpack("<H", payload[5:7])
            assert count <= rtxctl.NVM_READ_MAX
            return bytes(mem[offset:offset + count])
        if cmd == rtxctl.CMD_NVM_ERASE:
            assert offset % self.SECTOR == 0
            self.flash[offset:offset + self.SECTOR] = b"\xff" * self.SECTOR
            self.erases += 1
            return b""
        if cmd == rtxctl.CMD_NVM_WRITE:
            data = payload[5:]
            assert len(data) <= rtxctl.NVM_WRITE_MAX
            for i, b in enumerate(data):
                self.flash[offset + i] &= b
            self.writes += 1
            return b""
        raise AssertionError(cmd)


class FakeStackRadio:
    def __init__(self, data: bytes) -> None:
        self.data = data

    def command(self, cmd, payload=b"", timeout=0.5):
        assert cmd == rtxctl.CMD_STACKS
        return self.data


class Stacks(unittest.TestCase):
    def test_entries_decoded(self):
        data = (struct.pack("<8sII", b"ui", 2048, 700)
                + struct.pack("<8sII", b"dmr tick", 512, 96))
        self.assertEqual(rtxctl.thread_stacks(FakeStackRadio(data)),
                         [("ui", 2048, 700), ("dmr tick", 512, 96)])

    def test_empty_where_not_profiled(self):
        self.assertEqual(rtxctl.thread_stacks(FakeStackRadio(b"")), [])


class FakeC6000Radio:
    def __init__(self) -> None:
        self.sent = []

    def command(self, cmd, payload=b"", timeout=0.5):
        assert cmd == rtxctl.CMD_C6000
        self.sent.append(payload)
        if payload[0] == rtxctl.C6000_STATUS:
            return struct.pack("<BBIIIIII", 0x01, 0x05, 3, 400, 2, 1, 900, 1)
        if payload[0] == rtxctl.C6000_GET_DEVIATION:
            return struct.pack("<HHBBB", 2500, 2400, 0x6B, 0x37, 0)
        if payload[0] == rtxctl.C6000_GET_OPTIONS:
            return bytes([1, 0, 1, 0, 0, 3, 0, 2, 0])
        return b""


class C6000(unittest.TestCase):
    def test_status_decoded(self):
        st = rtxctl.c6000_status(FakeC6000Radio())
        self.assertTrue(st["m17"])
        self.assertFalse(st["ysf"])
        self.assertTrue(st["tx_active"])
        self.assertFalse(st["pa_on"])
        self.assertTrue(st["rx_active"])
        self.assertEqual((st["tx_sessions"], st["tx_slots"],
                          st["tx_underruns"], st["tx_timeouts"],
                          st["rx_blocks"], st["rx_restarts"]),
                         (3, 400, 2, 1, 900, 1))

    def test_status_size_matches_radio(self):
        # HOSTLINK_C6000_STATUS_BYTES in openrtx/include/core/hostlink.h
        self.assertEqual(rtxctl.C6000_STATUS_ENTRY.size, 26)

    def test_deviation_read_and_set(self):
        radio = FakeC6000Radio()
        rtxctl.c6000_set_deviation(radio, rtxctl.MODES["m17"], 2500)
        dev = rtxctl.c6000_deviation(radio, rtxctl.MODES["m17"])
        self.assertEqual(radio.sent, [bytes([0x02, 3, 0xC4, 0x09]),
                                      bytes([0x01, 3])])
        self.assertEqual(dev, {"target": 2500, "default": 2400,
                               "mod1": 0x6B, "mod2": 0x37,
                               "clipped": False})

    def test_options_read_and_set(self):
        radio = FakeC6000Radio()
        opts = rtxctl.c6000_options(radio)
        self.assertTrue(opts["selectable"])
        self.assertEqual((opts["chip_path"], opts["rx_invert_vhf"],
                          opts["rx_gain"], opts["dibits"]), (0, 1, 3, 2))

        opts["chip_path"] = rtxctl.parse_c6000_option("chip_path", "chip")
        opts["idle"] = rtxctl.parse_c6000_option("idle", "outer")
        rtxctl.c6000_set_options(radio, opts)
        # HOSTLINK_C6000_SET_OPTIONS: the settings without the first byte
        self.assertEqual(radio.sent[-1], bytes([0x04, 1, 1, 0, 0, 3, 3, 2,
                                                0]))


def no_report(_name, _done, _total):
    pass


class Nvm(unittest.TestCase):
    def test_areas_listed_until_enoent(self):
        areas = rtxctl.nvm_areas(FakeNorRadio())
        self.assertEqual([a.name for a in areas],
                         ["External flash", "Cal. data 1"])
        self.assertEqual(areas[0].file_name, "00-external_flash.bin")
        self.assertEqual(areas[1].flags, 0)

    def test_read_in_chunks(self):
        radio = FakeNorRadio()
        self.assertEqual(rtxctl.nvm_read(radio, 1, 10, 200),
                         radio.calib[10:210])

    def test_restore_writes_only_changed_sectors(self):
        radio = FakeNorRadio()
        radio.flash[:] = bytes(i & 0x7F for i in range(len(radio.flash)))
        image = bytearray(radio.flash)
        image[5000] ^= 0xFF        # one byte of sector 1
        image[3 * 4096:] = b"\xff" * 4096  # sector 3 left erased
        area = rtxctl.nvm_areas(radio)[0]
        written, skipped = rtxctl.nvm_restore_area(radio, area, bytes(image),
                                                   no_report)
        self.assertEqual((written, skipped), (2, 2))
        self.assertEqual(radio.flash, image)
        self.assertEqual(radio.erases, 2)
        self.assertEqual(radio.writes, 16)  # sector 3 needs no page written

    def test_restore_refuses_read_only_and_wrong_size(self):
        radio = FakeNorRadio()
        flash, calib = rtxctl.nvm_areas(radio)
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.nvm_restore_area(radio, calib, bytes(256), no_report)
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.nvm_restore_area(radio, flash, bytes(100), no_report)

    def test_restore_detects_bad_read_back(self):
        radio = FakeNorRadio()
        radio.flash[0] = 0x00
        area = rtxctl.nvm_areas(radio)[0]
        original = radio.command

        def no_erase(cmd, payload=b"", timeout=0.5):
            if cmd == rtxctl.CMD_NVM_ERASE:
                return b""   # the erase does nothing: 0x00 stays
            return original(cmd, payload, timeout)

        radio.command = no_erase
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.nvm_restore_area(radio, area,
                                    b"\xaa" * len(radio.flash), no_report)


if __name__ == "__main__":
    unittest.main()
