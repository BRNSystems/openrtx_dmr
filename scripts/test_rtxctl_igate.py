#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of rtxctl_igate.py that need no radio and no internet.
Run: python3 scripts/test_rtxctl_igate.py
"""

import contextlib
import io
import socket
import sys
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtxctl  # noqa: E402
import rtxctl_igate as igate  # noqa: E402


def address(call, last=False, repeated=False):
    name, _, ssid = call.partition("-")
    data = bytes(ord(c) << 1 for c in name.ljust(6))
    return data + bytes([0x60 | int(ssid or 0) << 1 | last | repeated << 7])


def frame(info, path=(), source="OM1AAA-9", destination="APRS"):
    """A name in path with a * has been repeated by that digipeater."""
    calls = [destination, source, *path]
    return b"".join(address(c.rstrip("*"), i == len(calls) - 1,
                            c.endswith("*"))
                    for i, c in enumerate(calls)) + b"\x03\xf0" + info


POSITION = b"!4808.92N/01706.46E>on the way"


class GateTest(unittest.TestCase):
    def setUp(self):
        self.gate = igate.Gate("OM1TST-10")

    def convert(self, ax25, now=0.0):
        return self.gate.convert(ax25, now)

    def test_position(self):
        line, why = self.convert(frame(POSITION, ["OM0X*", "WIDE1*",
                                                  "WIDE2-1"]))
        self.assertEqual(line, b"OM1AAA-9>APRS,OM0X,WIDE1*,WIDE2-1,qAO,"
                         b"OM1TST-10:" + POSITION)
        self.assertEqual(why, "")

    def test_direct(self):
        line, _ = self.convert(frame(POSITION))
        self.assertTrue(line.startswith(b"OM1AAA-9>APRS,qAO,OM1TST-10:"))

    def test_kept_off(self):
        for path in ("TCPIP", "TCPXX", "NOGATE", "RFONLY"):
            self.assertEqual(self.convert(frame(POSITION, [path])),
                             (None, path))
        self.assertEqual(self.convert(frame(b"?APRS?")), (None, "query"))
        self.assertEqual(self.convert(frame(b"")), (None, "empty"))

    def test_third_party(self):
        line, _ = self.convert(frame(b"}OM2BBB>APRS,OM0X*:" + POSITION,
                                     source="OM0GW"))
        self.assertEqual(line, b"OM2BBB>APRS,OM0X*,qAO,OM1TST-10:" + POSITION)
        for inner in (b"}OM2BBB>APRS,TCPIP,OM0X*:x", b"}OM2BBB:x", b"}",
                      b"}OM2BBB>APRS,OM0X*:}OM3C>APRS,TCPXX*:x"):
            self.assertIsNone(self.convert(frame(inner))[0], inner)
        # The path of the outer packet counts too
        self.assertIsNone(self.convert(
            frame(b"}OM2BBB>APRS:" + POSITION, ["RFONLY"]))[0])

    def test_one_line_only(self):
        line, _ = self.convert(frame(b">status\r\nOM9ZZZ>APRS,TCPIP*:evil"))
        self.assertEqual(line, b"OM1AAA-9>APRS,qAO,OM1TST-10:>status")
        self.assertEqual(self.convert(frame(b"\r\nOM9ZZZ>APRS:evil")),
                         (None, "empty"))

    def test_repeats(self):
        self.assertIsNotNone(self.convert(frame(POSITION), 0.0)[0])
        again = frame(POSITION, ["OM0X*"])
        self.assertEqual(self.convert(again, 5.0), (None, "repeat"))
        self.assertIsNotNone(self.convert(again, 40.0)[0])

    def test_not_aprs(self):
        good = frame(POSITION)
        for bad in (b"", good[:10], good.replace(b"\x03\xf0", b"\x3f\xf0", 1),
                    address("APRS", True) + b"\x03\xf0x", b"\x01" * 200):
            self.assertIsNone(self.convert(bad)[0], bad)

    def test_long(self):
        path = [f"WIDE{i}-1" for i in range(1, 8)]
        self.assertEqual(self.convert(frame(b">" + b"x" * 600, path))[1],
                         "too long")


class ServerTest(unittest.TestCase):
    """Against a server on this PC."""

    def setUp(self):
        self.listener = socket.create_server(("127.0.0.1", 0))
        self.server = igate.Server("127.0.0.1",
                                   self.listener.getsockname()[1],
                                   "OM1TST-10", "12345")
        self.errors = io.StringIO()
        redirect = contextlib.redirect_stderr(self.errors)
        redirect.__enter__()
        self.addCleanup(redirect.__exit__, None, None, None)
        self.addCleanup(self.listener.close)
        self.addCleanup(self.server.close)

    def connect(self, answer):
        self.server.poll(0.0)
        peer, _ = self.listener.accept()
        self.addCleanup(peer.close)
        login = peer.recv(200)
        peer.sendall(b"# hello\r\n" + answer)
        time.sleep(0.05)
        self.server.poll(1.0)
        return peer, login

    def test_login_and_send(self):
        self.assertFalse(self.server.send(b"early", 0.0))
        peer, login = self.connect(
            b"# logresp OM1TST-10 verified, server T2TEST\r\n"
            b"OM5X>APRS::OM1TST-10:ignored\r\n")
        self.assertEqual(login, b"user OM1TST-10 pass 12345 vers "
                         b"OpenRTX-iGate 1.0\r\n")
        self.assertTrue(self.server.send(b"A>B:c", 1.0))
        self.assertEqual(peer.recv(100), b"A>B:c\r\n")

    def test_unverified(self):
        with self.assertRaises(igate.LoginRefused):
            self.connect(b"# logresp OM1TST-10 unverified, server T\r\n")

    def test_lost_and_again(self):
        peer, _ = self.connect(b"# logresp OM1TST-10 verified, server T\r\n")
        peer.close()
        time.sleep(0.05)
        self.server.poll(2.0)
        self.assertIsNone(self.server.sock)
        self.assertFalse(self.server.send(b"late", 3.0))
        self.server.poll(5.0)
        self.assertIsNone(self.server.sock)
        self.server.poll(12.1)
        self.assertIsNotNone(self.server.sock)

    def test_silent(self):
        self.connect(b"# logresp OM1TST-10 verified, server T\r\n")
        self.server.poll(200.0)
        self.assertIsNone(self.server.sock)


class FakeLink:
    def __init__(self):
        self.sent = []

    def status(self):
        return {"mode": rtxctl.MODES["aprs"]}

    def command(self, cmd, payload=b""):
        self.sent.append((cmd, payload))
        return b""

    def close(self):
        pass


class MainTest(unittest.TestCase):
    def run_main(self, *argv):
        """The exit code, the output, and the link; one packet is heard."""
        link = FakeLink()
        event = mock.Mock(type=rtxctl.EVT_KISS, payload=frame(POSITION))
        out = io.StringIO()
        with mock.patch.object(rtxctl, "Link", return_value=link), \
                mock.patch.object(rtxctl, "next_events",
                                  side_effect=[[event], KeyboardInterrupt]), \
                mock.patch.object(igate.socket, "create_connection",
                                  side_effect=OSError("refused")) as connect, \
                contextlib.redirect_stdout(out), \
                contextlib.redirect_stderr(io.StringIO()):
            code = igate.main(["-p", "none", *argv])
        return code, out.getvalue(), link, connect

    def test_dry_run(self):
        for argv in ([], ["--callsign", "OM1TST-10"],
                     ["--dry-run", "--server", "x", "--callsign", "OM1TST-10",
                      "--passcode", "1"]):
            code, out, link, connect = self.run_main(*argv)
            self.assertEqual(code, 0)
            self.assertIn("would send: OM1AAA-9>APRS,qAO,", out)
            connect.assert_not_called()
            # Never anything to transmit
            self.assertEqual(link.sent, [
                (rtxctl.CMD_KISS, bytes([rtxctl.KISS_START])),
                (rtxctl.CMD_KISS, bytes([rtxctl.KISS_STOP]))])

    def test_connects_only_when_complete(self):
        full = {"--server": "x", "--callsign": "OM1TST-10",
                "--passcode": "12345"}
        for left_out in ("--callsign", "--passcode"):
            argv = [w for k, v in full.items() if k != left_out
                    for w in (k, v)]
            code, _, _, connect = self.run_main(*argv)
            self.assertEqual(code, 2)
            connect.assert_not_called()
        for wrong in ({"--passcode": "-1"}, {"--callsign": "me"},
                      {"--server": "x:y"}):
            argv = [f"{k}={v}" for k, v in {**full, **wrong}.items()]
            code, _, _, connect = self.run_main(*argv)
            self.assertEqual(code, 2, wrong)
            connect.assert_not_called()

        code, out, _, connect = self.run_main(
            *(w for pair in full.items() for w in pair))
        self.assertEqual(code, 0)
        connect.assert_called_once()
        self.assertIn("no connection: ", out)


if __name__ == "__main__":
    unittest.main()
