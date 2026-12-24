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


class Scan(unittest.TestCase):
    def test_status_decoded(self):
        payload = struct.pack("<BBIHIBB", 2, 0x02, 7, 4, 433125000, 1, 3)
        st = rtxctl.decode_scan_status(payload)
        self.assertEqual(st["state"], "stopped")
        self.assertEqual(st["list"], "channels")
        self.assertTrue(st["priority"])
        self.assertEqual((st["channel"], st["rx_frequency"]), (5, 433125000))
        self.assertEqual((st["deleted"], st["skipped"]), (1, 3))
        self.assertIn("channel 5", rtxctl.format_scan_status(st))

    def test_vfo_status_has_no_channel(self):
        payload = struct.pack("<BBIHIBB", 1, 0x01, 40, 0xFFFF, 145500000, 0,
                              0)
        st = rtxctl.decode_scan_status(payload)
        self.assertEqual((st["list"], st["channel"]), ("vfo", None))
        self.assertIn("entry 40", rtxctl.format_scan_status(st))

    def test_settings_round_trip(self):
        payload = struct.pack("<BBHHIIH5HB", 1, 1, 2500, 7000, 430000000,
                              440000000, 90, 60, 250, 360, 160, 200, 1)
        s = rtxctl.decode_scan_settings(payload)
        self.assertEqual((s["resume"], s["ptt"]), ("time", "stay"))
        self.assertEqual((s["hang"], s["dwell"]), (2.5, 7.0))
        self.assertEqual((s["guard"], s["listen_dmr"]), (90, 360))
        self.assertTrue(s["priority_on_stop"])
        self.assertEqual(rtxctl.encode_scan_settings(s), payload)

    def test_mhz_to_hz(self):
        self.assertEqual(rtxctl.mhz_to_hz(433.0125), 433012500)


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



class DualWatch(unittest.TestCase):
    STATUS = struct.pack("<BBBBBBHHBHIIB", 1, 1, 0, 1, 1, 7, 3000, 1500, 0,
                         0, 433500000, 433500000, 1)

    def test_status_layout(self):
        self.assertEqual(len(self.STATUS), 22)
        st = rtxctl.parse_dual_status(self.STATUS)
        self.assertEqual(st["side"], "B")
        self.assertTrue(st["on"])
        self.assertEqual(st["mode"], "switch")
        self.assertTrue(st["away"])
        self.assertEqual(st["last"], "hold")
        self.assertEqual(st["count"], 7)
        self.assertEqual((st["quiet_ms"], st["interval_ms"]), (3000, 1500))
        self.assertEqual(st["other_rx"], 433500000)
        self.assertEqual(st["other_mode"], "FM")

    def test_status_text(self):
        text = rtxctl.format_dual_status(rtxctl.parse_dual_status(
            self.STATUS))
        self.assertIn("side B shown", text)
        self.assertIn("A: VFO 433.50000 MHz FM", text)
        self.assertIn("receiving there", text)

    def test_codes(self):
        self.assertEqual(rtxctl.CMD_DUAL_WATCH, 0x61)
        self.assertEqual(rtxctl.EVT_DUAL_WATCH, 0x4B)

    def test_settings_round_trip(self):
        raw = struct.pack("<BBHHHHBB", 1, 1, 3000, 1500, 2000, 90, 2, 1)
        st = rtxctl.parse_dual_settings(raw)
        self.assertEqual((st["on"], st["mode"], st["alert"], st["ptt"]),
                         ("on", "stay", "never", "heard"))
        self.assertEqual((st["hold"], st["settle"]), (2.0, 0.09))
        self.assertEqual(rtxctl.build_dual_settings(st), raw)
        self.assertIn("settle 90 ms",
                      rtxctl.format_dual_settings(st))

    def test_parser(self):
        args = rtxctl.build_parser().parse_args(
            ["dual", "set", "--mode", "stay", "--quiet", "2.5"])
        self.assertEqual((args.op, args.mode, args.quiet),
                         ("set", "stay", 2.5))

if __name__ == "__main__":
    unittest.main()
