#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of rtxctl_rigctld.py that need no radio.
Run: python3 scripts/test_rtxctl_rigctld.py

The answers follow the examples and the text of the manual page rigctld(1).
"""

import socket
import struct
import sys
import threading
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtxctl  # noqa: E402
import rtxctl_rigctld as rigctld  # noqa: E402


class FakeRadio:
    """The host link commands the script uses."""

    def __init__(self):
        self.mode, self.bandwidth, self.rssi = 1, 1, -103
        self.freqs = [(433_500_000, 433_500_000), (145_500_000, 144_900_000)]
        self.side = 0
        self.converter = 0
        self.ptt = False
        self.tx_disabled = False
        self.sent = []
        self.fail = None
        self.lost = ""

    def status(self):
        if self.fail:
            raise self.fail
        rx, tx = self.freqs[self.side]
        return {"mode": self.mode, "op": 2 if self.ptt else 1, "rx": rx,
                "tx": tx, "rssi": self.rssi, "bandwidth": self.bandwidth,
                "squelch": -110, "converter": self.converter}

    def command(self, cmd, payload=b""):
        if self.fail:
            raise self.fail
        self.sent.append((cmd, payload))
        if cmd == rtxctl.CMD_SET_FREQ:
            freqs = struct.unpack("<II", payload)
            if not all(136e6 <= f < 174e6 or 400e6 <= f < 480e6
                       for f in freqs):
                raise rtxctl.LinkError("out of range", -34)
            self.freqs[self.side] = freqs
        elif cmd == rtxctl.CMD_SET_MODE:
            self.mode = payload[0]
        elif cmd == rtxctl.CMD_SET_BANDWIDTH:
            self.bandwidth = payload[0]
        elif cmd == rtxctl.CMD_PTT:
            self.ptt = bool(payload[0]) and not self.tx_disabled
        elif cmd == rtxctl.CMD_PING:
            return struct.pack("<BH10s", 1, 768, b"FAKE")
        elif cmd == rtxctl.CMD_DUAL_WATCH:
            if payload[0] == rtxctl.DUAL_SELECT:
                self.side = payload[1]
                return b""
            return bytes([self.side]) + bytes(21)
        return b""


class Case(unittest.TestCase):
    def setUp(self):
        self.radio = FakeRadio()
        self.warnings = []
        self.rig = self.make_rig()
        for name in ("APPLY_S", "PTT_START_S"):
            patch = mock.patch.object(rigctld, name, 0.05)
            patch.start()
            self.addCleanup(patch.stop)

    def make_rig(self, **options):
        return rigctld.Rig(self.radio, warn=self.warnings.append, **options)

    def ask(self, line, client=None):
        return rigctld.execute(self.rig, line, client)

    def check(self, line, answer):
        self.assertEqual(self.ask(line), answer, line)


class Protocol(Case):
    def test_short_and_long(self):
        self.check("f", "433500000\n")
        self.check("\\get_freq", "433500000\n")
        self.check("F 145500000", "RPRT 0\n")
        self.check("\\set_freq 145500000.000000", "RPRT 0\n")
        self.check("F145500000", "RPRT 0\n")
        self.check("m", "FM\n25000\n")

    def test_extended(self):
        # Form of the examples in the manual page
        self.check("+M FM 12500", "set_mode: FM 12500\nRPRT 0\n")
        self.check("+\\get_mode",
                   "get_mode:\nMode: FM\nPassband: 12500\nRPRT 0\n")
        self.check("|\\get_mode",
                   "get_mode:|Mode: FM|Passband: 12500|RPRT 0\n")
        self.check(";l STRENGTH", "get_level: STRENGTH;-10;RPRT 0\n")
        self.check("+_", "get_info:\nInfo: OpenRTX FAKE\nRPRT 0\n")

    def test_errors(self):
        self.check("\\no_such_command", "RPRT -1\n")
        self.check("+\\no_such_command", "RPRT -1\n")
        self.check("$", "RPRT -1\n")
        self.check("F", "RPRT -1\n")
        self.check("F nan", "RPRT -1\n")
        self.check("F -5", "RPRT -1\n")
        self.check("F 1e30", "RPRT -1\n")
        self.check("+F abc", "set_freq: abc\nRPRT -1\n")
        self.check("F 7100000", "RPRT -1\n")  # Refused by the radio
        self.check("L AF 0.5", "RPRT -11\n")
        self.check("J 100", "RPRT -11\n")
        self.check("l SWR", "RPRT -1\n")

    def test_radio_errors(self):
        self.radio.fail = rtxctl.LinkError("no response from the radio")
        self.check("f", "RPRT -5\n")
        self.check("+f", "get_freq:\nRPRT -5\n")
        self.radio.fail = rtxctl.LinkError("busy", -rtxctl.EBUSY)
        self.check("f", "RPRT -9\n")
        self.radio.fail = OSError("gone")
        self.check("f", "RPRT -6\n")

    def test_what_clients_ask_first(self):
        self.check("\\chk_vfo", "0\n")
        self.check("+\\chk_vfo", "ChkVFO: 0\n")
        self.check("\\get_powerstat", "1\n")
        lines = self.ask("\\dump_state").splitlines()
        self.assertEqual(lines[0], "0")
        ends = [i for i, line in enumerate(lines)
                if line == "0 0 0 0 0 0 0"]
        self.assertEqual(ends, [5, 8])
        for line in lines[3:5] + lines[6:8]:
            self.assertEqual(len(line.split()), 7)
        pairs = [i for i, line in enumerate(lines) if line == "0 0"]
        self.assertEqual(pairs, [10, 13])
        # RIT, XIT, IF, announcements, preamplifiers, attenuators, 6 masks
        self.assertEqual(len(lines) - 14, 12)
        self.assertEqual(int(lines[-4], 0), 1 << 30)  # STRENGTH

    def test_choices(self):
        self.check("M ?", "FM PKTFM\n")
        self.check("l ?", "STRENGTH\n")


class Settings(Case):
    def test_mode(self):
        self.check("M FM 0", "RPRT 0\n")
        self.check("M FM -1", "RPRT 0\n")
        self.assertEqual(self.radio.sent, [])  # Nothing to change
        self.check("M FM 8000", "RPRT 0\n")
        self.assertEqual(self.radio.bandwidth, 0)
        self.check("M PKTFM 0", "RPRT 0\n")
        self.assertEqual(self.radio.mode, rtxctl.MODES["aprs"])
        self.check("M USB 0", "RPRT -1\n")

    def test_digital_mode_stays(self):
        self.radio.mode = rtxctl.MODES["dmr"]
        self.check("m", "PKTFM\n25000\n")
        self.check("M PKTFM 0", "RPRT 0\n")
        self.assertEqual(self.radio.mode, rtxctl.MODES["dmr"])
        self.check("M FM 0", "RPRT 0\n")
        self.assertEqual(self.radio.mode, rtxctl.MODES["fm"])

    def test_vfo(self):
        self.check("v", "VFOA\n")
        self.check("V VFOB", "RPRT 0\n")
        self.check("v", "VFOB\n")
        self.check("f", "145500000\n")
        self.check("V currVFO", "RPRT 0\n")
        self.check("V MEM", "RPRT -16\n")

    def test_split(self):
        self.check("s", "0\nVFOA\n")
        self.check("S 1 VFOB", "RPRT 0\n")
        self.check("+s", "get_split_vfo:\nSplit: 1\nTX VFO: VFOB\nRPRT 0\n")
        self.check("I 435000000", "RPRT 0\n")
        self.check("F 434000000", "RPRT 0\n")  # TX stays
        self.assertEqual(self.radio.freqs[0], (434_000_000, 435_000_000))
        self.check("i", "435000000\n")
        self.check("k", "435000000\nFM\n25000\n")
        self.check("S 0 VFOA", "RPRT 0\n")
        self.assertEqual(self.radio.freqs[0], (434_000_000, 434_000_000))
        self.check("F 433000000", "RPRT 0\n")
        self.check("i", "433000000\n")

    def test_split_mode(self):
        self.check("X FM 0", "RPRT 0\n")
        self.check("X PKTFM 0", "RPRT -9\n")
        self.check("K 435000000 FM 25000", "RPRT 0\n")
        self.check("i", "435000000\n")

    def test_tuning_drops_a_shift_nobody_asked_for(self):
        self.radio.side = 1
        self.check("s", "1\nVFOB\n")
        self.check("F 145000000", "RPRT 0\n")
        self.assertEqual(self.radio.freqs[1], (145_000_000, 145_000_000))

    def test_converter(self):
        self.radio.converter = 10_057_000_000
        self.check("f", "10490500000\n")
        self.check("F 10489550000", "RPRT 0\n")
        self.assertEqual(self.radio.freqs[0], (432_550_000, 432_550_000))
        self.check("I 10489600000", "RPRT 0\n")
        self.check("i", "10489600000\n")
        self.check("F 433500000", "RPRT -1\n")
        self.assertIn("10457000000 10537000000 0x1020",
                      self.ask("\\dump_state"))

    def test_signal(self):
        self.radio.rssi = -93
        self.check("l STRENGTH", "0\n")  # S9
        self.check("\\get_dcd", "1\n")
        self.radio.rssi = -120
        self.check("l STRENGTH", "-27\n")
        self.check("\\get_dcd", "0\n")


class Ptt(Case):
    def test_refused_by_default(self):
        self.check("T 1", "RPRT -9\n")
        self.assertEqual(self.radio.sent, [])
        self.assertEqual(len(self.warnings), 1)
        self.check("t", "0\n")
        self.check("T 0", "RPRT 0\n")

    def test_allowed(self):
        self.rig = self.make_rig(allow_ptt=True)
        self.check("T 1", "RPRT 0\n")
        self.check("t", "1\n")
        self.check("T 0", "RPRT 0\n")
        self.check("t", "0\n")
        self.check("T 4", "RPRT -1\n")

    def test_radio_decides(self):
        self.rig = self.make_rig(allow_ptt=True)
        self.radio.tx_disabled = True
        self.check("T 1", "RPRT -9\n")
        self.assertEqual(self.radio.sent[-1], (rtxctl.CMD_PTT, b"\x00"))
        self.assertIsNone(self.rig.ptt_owner)

    def test_keepalive_and_limit(self):
        self.rig = self.make_rig(allow_ptt=True, tx_limit_s=10)
        self.rig.keep_ptt()
        self.assertEqual(self.radio.sent, [])
        self.ask("T 1")
        self.rig.keep_ptt()
        self.assertEqual(self.radio.sent, [(rtxctl.CMD_PTT, b"\x01")] * 2)
        self.rig.ptt_since -= 10
        self.rig.keep_ptt()
        self.assertFalse(self.radio.ptt)
        self.assertIsNone(self.rig.ptt_owner)


class Network(Case):
    def setUp(self):
        super().setUp()
        self.rig = self.make_rig(allow_ptt=True)
        self.server = rigctld.Server(("127.0.0.1", 0), self.rig)
        thread = threading.Thread(target=self.server.serve_forever,
                                  args=(0.02,), daemon=True)
        thread.start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def connect(self):
        client = socket.create_connection(self.server.server_address,
                                          timeout=5)
        self.addCleanup(client.close)
        return client

    def test_lines_and_end(self):
        client = self.connect()
        client.sendall(b"f\n\n# comment\n+t\nq\n")
        with client.makefile("rb") as stream:
            self.assertEqual(stream.read(),
                             b"433500000\nget_ptt:\nPTT: 0\nRPRT 0\nRPRT 0\n")

    def test_too_long_line_ends_it(self):
        client = self.connect()
        client.sendall(b"f" * (rigctld.LINE_MAX + 1))
        try:
            self.assertEqual(client.recv(100), b"")
        except ConnectionResetError:
            pass

    def test_ptt_ends_with_its_client(self):
        first, second = self.connect(), self.connect()
        first.sendall(b"T 1\n")
        self.assertEqual(first.recv(100), b"RPRT 0\n")
        second.sendall(b"t\nq\n")
        with second.makefile("rb") as stream:
            self.assertEqual(stream.read(), b"1\nRPRT 0\n")
        self.assertTrue(self.radio.ptt)
        first.close()
        end = time.monotonic() + 5
        while self.radio.ptt and (time.monotonic() < end):
            time.sleep(0.01)
        self.assertFalse(self.radio.ptt)


if __name__ == "__main__":
    unittest.main()
