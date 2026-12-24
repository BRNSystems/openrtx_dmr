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


STATUS_V1 = struct.pack("<BBIIhIBIBBIBIB", 1, 1, 145500000, 145500000, -90,
                        1000, 1, 0, 0, 0, 0, 0, 0, 0)


class Status(unittest.TestCase):
    def test_old_firmware_has_no_rssi_fields(self):
        st = rtxctl.parse_status(STATUS_V1)
        self.assertEqual(st["rssi"], -90)
        self.assertNotIn("raw_rssi", st)

    def test_rssi_fields(self):
        st = rtxctl.parse_status(STATUS_V1 + struct.pack("<hbbb", -95, -110,
                                                         5, -3))
        self.assertEqual((st["raw_rssi"], st["squelch"], st["offset_vhf"],
                          st["offset_uhf"]), (-95, -110, 5, -3))

    def test_measured_offset_of_the_rx_band(self):
        vhf = {"rx": 145500000, "offset_vhf": 0, "offset_uhf": -3}
        uhf = {"rx": 433500000, "offset_vhf": 7, "offset_uhf": 0}
        self.assertEqual(rtxctl.measured_offsets(vhf, [-94, -96], -100),
                         (-5, -3))
        self.assertEqual(rtxctl.measured_offsets(uhf, [-110], -100),
                         (7, 10))

    def test_error_names_still_known(self):
        self.assertIsInstance(rtxctl.status_text(-34), str)

    def test_measured_offset_out_of_range(self):
        st = {"rx": 145500000, "offset_vhf": 0, "offset_uhf": 0}
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.measured_offsets(st, [-40], -100)
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.measured_offsets(st, [], -100)


# Byte for byte as core/hostlink_scope.c and core/hostlink_foxhunt.c write
# them, little endian
SCOPE_GET = bytes([1, 0]) + (145500000).to_bytes(4, "little") \
    + (145500000).to_bytes(4, "little") + bytes([3, 1, 1]) \
    + (12500).to_bytes(4, "little") + bytes([64])
SWEEP = (7).to_bytes(4, "little") + (145100000).to_bytes(4, "little") \
    + (12500).to_bytes(4, "little") + bytes([3]) + bytes([0x9C, 0x80, 0xC4])
FOX_GET = bytes([1, 1, 2]) + (-90 & 0xFFFF).to_bytes(2, "little") \
    + bytes([-120 & 0xFF]) + (1100).to_bytes(2, "little") \
    + (300).to_bytes(2, "little") + (3000).to_bytes(2, "little") \
    + bytes([1]) + (-70 & 0xFFFF).to_bytes(2, "little") + bytes([1]) \
    + (48148600).to_bytes(4, "little") \
    + (-17107000 & 0xFFFFFFFF).to_bytes(4, "little") \
    + (250).to_bytes(4, "little") + (45).to_bytes(2, "little")


class ScopeAndFoxHunt(unittest.TestCase):
    def test_codes_as_allocated(self):
        self.assertEqual((rtxctl.CMD_SCOPE, rtxctl.CMD_FOX_HUNT),
                         (0x62, 0x63))
        self.assertEqual((rtxctl.EVT_SCOPE, rtxctl.EVT_FOX_HUNT),
                         (0x47, 0x48))

    def test_scope_state(self):
        st = rtxctl.parse_scope_state(SCOPE_GET)
        self.assertEqual(len(SCOPE_GET),
                         struct.calcsize(rtxctl.SCOPE_GET_FORMAT))
        self.assertTrue(st["active"])
        self.assertEqual(st["center"], 145500000)
        self.assertEqual(rtxctl.SCOPE_STEPS_HZ[st["step_index"]],
                         st["step_hz"])
        self.assertEqual(rtxctl.SCOPE_BINS[st["bins_index"]], st["bins"])

    def test_sweep(self):
        sweep = rtxctl.parse_sweep(SWEEP)
        self.assertEqual(sweep["seq"], 7)
        self.assertEqual(sweep["levels"], [-100, None, -60])
        text = rtxctl.sweep_text(sweep).splitlines()
        self.assertEqual(len(text), 4)
        self.assertIn("145.11250", text[2])
        self.assertIn("---", text[2])

    def test_fox_state(self):
        self.assertEqual(len(FOX_GET),
                         struct.calcsize(rtxctl.FOX_GET_FORMAT))
        st = rtxctl.parse_fox_state(FOX_GET)
        self.assertEqual((st["level"], st["squelch"], st["max"]),
                         (-90, -120, -70))
        self.assertEqual((st["low"], st["high"]), (300, 3000))
        self.assertEqual(rtxctl.FOX_PITCHES[st["pitch_index"]], "300-3000")
        self.assertEqual((st["max_lat"], st["max_lon"]),
                         (48148600, -17107000))
        self.assertEqual((st["distance"], st["bearing"]), (250, 45))
        self.assertIn("250 m away", rtxctl.fox_text(st))

    def test_fox_without_position(self):
        payload = FOX_GET[:24] + bytes([0xFF] * 6)
        st = rtxctl.parse_fox_state(payload)
        self.assertIsNone(st["distance"])
        self.assertIsNone(st["bearing"])

    def test_parser(self):
        args = rtxctl.build_parser().parse_args(
            ["scope", "set", "--step", "25", "--bins", "128"])
        self.assertEqual((args.op, args.step, args.bins), ("set", 25.0, 128))
        args = rtxctl.build_parser().parse_args(["fox"])
        self.assertEqual(args.op, "get")


# The variants, after the payloads above, as the firmware appends them
SCOPE_VARIANTS = bytes([1, 3]) + (2000).to_bytes(2, "little") \
    + bytes([1, 3, 0, 3, -67 & 0xFF]) + (500).to_bytes(2, "little")
SWEEP_WRAP = bytes([2, 0]) + (226000000).to_bytes(4, "little", signed=True)
FOX_VARIANTS = bytes([2, 50, 3, -60 & 0xFF, 2]) \
    + (1000).to_bytes(2, "little") + (600).to_bytes(2, "little")


class ScopeAndFoxVariants(unittest.TestCase):
    def args(self, *argv):
        return rtxctl.build_parser().parse_args(list(argv))

    def test_scope_variants(self):
        payload = SCOPE_GET + SCOPE_VARIANTS
        self.assertEqual(len(payload), 29)
        st = rtxctl.parse_scope_state(payload)
        self.assertEqual((st["wrap"], st["settle_us"], st["keep_first"]),
                         (1, 2000, 1))
        self.assertEqual((st["decay_db"], st["top_dbm"], st["event_ms"]),
                         (0, -67, 500))
        self.assertEqual(rtxctl.SCOPE_SETTLE_US[st["settle_index"]],
                         st["settle_us"])
        self.assertEqual(rtxctl.SCOPE_TOPS[st["range_index"]], st["top_dbm"])

    def test_old_firmware_without_variants(self):
        st = rtxctl.parse_scope_state(SCOPE_GET)
        self.assertNotIn("wrap", st)
        self.assertEqual(rtxctl.scope_settings(st, self.args(
            "scope", "set", "--bins", "128")), bytes([3, 2, 1]))
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.scope_settings(st, self.args("scope", "set", "--wrap",
                                                "wrap"))

    def test_scope_set_payload(self):
        st = rtxctl.parse_scope_state(SCOPE_GET + SCOPE_VARIANTS)
        args = self.args("scope", "set", "--wrap", "stop", "--settle", "250",
                         "--first", "drop", "--decay", "2", "--top", "-37")
        self.assertEqual(rtxctl.scope_settings(st, args),
                         bytes([3, 1, 1, 0, 1, 0, 1, 1]))
        # Options not given keep the radio's values
        self.assertEqual(rtxctl.scope_settings(st, self.args("scope", "set")),
                         bytes([3, 1, 1, 1, 3, 1, 3, 3]))

    def test_sweep_wrap(self):
        # Bins from 2 on are 226 MHz higher: VHF top on to UHF
        sweep = rtxctl.parse_sweep(SWEEP + SWEEP_WRAP)
        self.assertEqual(sweep["freqs"][:2], [145100000, 145112500])
        self.assertEqual(sweep["freqs"][2], 145125000 + 226000000)
        below = SWEEP + bytes([1, 1]) + (-5000000).to_bytes(4, "little",
                                                            signed=True)
        sweep = rtxctl.parse_sweep(below)
        self.assertEqual(sweep["freqs"][0], 140100000)
        self.assertEqual(sweep["freqs"][1], 145112500)
        self.assertEqual(rtxctl.parse_sweep(SWEEP)["freqs"][2], 145125000)

    def test_fox_variants(self):
        st = rtxctl.parse_fox_state(FOX_GET + FOX_VARIANTS)
        self.assertEqual(len(FOX_GET + FOX_VARIANTS), 39)
        self.assertEqual((st["volume"], st["top_dbm"], st["period_ms"]),
                         (50, -60, 1000))
        self.assertIn("50 %", rtxctl.fox_text(st))
        args = self.args("fox", "set", "--volume", "speaker", "--top", "-30",
                         "--beep-period", "300")
        self.assertEqual(rtxctl.fox_settings(st, args),
                         bytes([1, 2, 0, 1, 1]))

    def test_events_period(self):
        self.assertEqual(rtxctl.events_payload(self.args("scope", "watch")),
                         bytes([1, 0, 0]))
        self.assertEqual(rtxctl.events_payload(
            self.args("fox", "watch", "--period", "1000")),
            bytes([1, 0xE8, 0x03]))


if __name__ == "__main__":
    unittest.main()
