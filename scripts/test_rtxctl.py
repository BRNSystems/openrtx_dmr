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

import argparse
import binascii
import contextlib
import hmac
import io
import json
import os
import queue
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import unittest.mock
import wave
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtxctl  # noqa: E402

PING_FRAME = "01012310"
PING_SLIP = "c001012310c0"
ESCAPE_FRAME = "1107c0db00100c"
ESCAPE_SLIP = "c01107dbdcdbdd00100cc0"


class FakeNetLink:
    """The host link's side of rtxctl.py nc, with an echo at the far end."""

    def __init__(self):
        self.commands = []
        self.waiting = b""
        self.state = 3
        self.flags = rtxctl.NET_CAN_WRITE
        self.error = 0

    def command(self, cmd, payload=b""):
        assert cmd == rtxctl.CMD_NET
        self.commands.append(payload)
        op, data = payload[0], payload[1:]
        if op == rtxctl.NET_STATUS:
            flags = self.flags | (rtxctl.NET_UNREAD if self.waiting else 0)
            return struct.pack("<BBh", self.state, flags, self.error)
        if op == rtxctl.NET_READ:
            data, self.waiting = self.waiting, b""
            return data
        if op == rtxctl.NET_WRITE:
            taken = data[:150]
            self.waiting += taken
            return struct.pack("<H", len(taken))
        return b""


class RadioConnection(unittest.TestCase):
    def test_stream(self):
        link = FakeNetLink()
        with contextlib.redirect_stderr(io.StringIO()):
            conn = rtxctl.RadioConnection(link, "2308094", 7, False)
            self.assertEqual(link.commands[0], b"\0\0\x07\x002308094")
            text = bytes(range(256)) * 3
            conn.send(text)
            received = b"".join(conn.step() for _ in range(20))
        self.assertEqual(received, text)
        self.assertEqual(conn.to_send, [])

    def test_datagrams(self):
        conn = rtxctl.RadioConnection(FakeNetLink(), "2308094", 7, True)
        conn.send(b"one\ntwo\n\n")
        self.assertEqual(conn.to_send, [b"one", b"two"])

    def test_why_nothing_happens(self):
        link = FakeNetLink()
        conn = rtxctl.RadioConnection(link, "2308094", 7, False)
        out = io.StringIO()
        with contextlib.redirect_stderr(out):
            link.flags |= rtxctl.NET_LIMITED
            conn.step()
            conn.step()
            self.assertEqual(out.getvalue().count("used up"), 1)
            link.state = rtxctl.NET_STATES.index("failed")
            link.error = -113
            with self.assertRaisesRegex(rtxctl.LinkError, "no way to"):
                conn.step()

    def test_shell_answer(self):
        # The same as in tests/unit/net_talk.cpp
        self.assertEqual(
            rtxctl.shell_answer("secret", b"0123456789abcdef" * 2),
            b"876658779d86a55017700c165d8f3bf1")


class PcNetwork(unittest.TestCase):
    """rtxctl.py -p udp nc against a server on this PC."""

    CHALLENGE = b"0123456789abcdef" * 2

    def nc(self, *args, typed=b""):
        """Run it; its exit status, output and errors."""
        out = io.TextIOWrapper(io.BytesIO())
        err = io.StringIO()
        with unittest.mock.patch.object(
                rtxctl, "Link", side_effect=AssertionError("host link")), \
                unittest.mock.patch.object(
                    rtxctl, "read_input",
                    lambda q: [q.put(d) for d in (typed, b"") if d or typed]
                    ), \
                unittest.mock.patch.dict(os.environ,
                                         {"OPENRTX_PASSWORD": "secret"}), \
                contextlib.redirect_stdout(out), \
                contextlib.redirect_stderr(err):
            status = rtxctl.main(["-p", "udp", "nc", *args])
        return status, out.buffer.getvalue(), err.getvalue()

    def serve(self, talk):
        server = socket.create_server(("127.0.0.1", 0))
        self.addCleanup(server.close)
        server.settimeout(10)

        def run():
            conn, _ = server.accept()
            with conn, conn.makefile("rwb", buffering=0) as stream:
                conn.settimeout(10)
                talk(stream)
        thread = threading.Thread(target=run, daemon=True)
        thread.start()
        self.addCleanup(thread.join, 10)
        return str(server.getsockname()[1])

    def test_shell(self):
        lines = []

        def talk(stream):
            stream.write(b"OpenRTX challenge: " + self.CHALLENGE[:9])
            time.sleep(0.05)
            stream.write(self.CHALLENGE[9:] + b"\r\nAnswer: ")
            lines.append(stream.readline())
            stream.write(b"Welcome\r\n")
            lines.append(stream.readline())
            stream.write(b"fine\r\n")

        port = self.serve(talk)
        status, out, err = self.nc("--shell", "127.0.0.1", port,
                                   typed=b"status\n")
        self.assertEqual((status, err), (0, ""))
        self.assertEqual(lines, [
            rtxctl.shell_answer("secret", self.CHALLENGE) + b"\r\n",
            b"status\n"])
        self.assertTrue(out.endswith(b"Answer: Welcome\r\nfine\r\n"))

    def test_wait_and_length(self):
        got = []

        def talk(stream):
            while data := stream.read(4096):
                got.append(data)

        text = bytes(range(256)) * 50
        port = self.serve(talk)
        self.assertEqual(self.nc("127.0.0.1", port, "--wait", "0.3",
                                 typed=text), (0, b"", ""))
        self.doCleanups()
        self.assertEqual(b"".join(got), text)

    def test_datagrams(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
            server.bind(("127.0.0.1", 0))
            server.settimeout(10)
            got = []

            def run():
                for _ in range(2):
                    data, peer = server.recvfrom(2048)
                    got.append(data)
                    server.sendto(data.upper(), peer)
            thread = threading.Thread(target=run, daemon=True)
            thread.start()
            status, out, _ = self.nc(
                "127.0.0.1", str(server.getsockname()[1]), "--udp",
                "--wait", "0.3", typed=b"one\ntwo\n")
            thread.join(10)
        self.assertEqual((status, got, out), (0, [b"one", b"two"], b"ONETWO"))

    def test_nobody_there(self):
        with socket.create_server(("127.0.0.1", 0)) as server:
            port = str(server.getsockname()[1])
        status, _, err = self.nc("127.0.0.1", port)
        self.assertEqual(status, 1)
        self.assertIn("no connection to 127.0.0.1", err)

    def test_dmr_id(self):
        with unittest.mock.patch.object(socket, "create_connection",
                                        side_effect=OSError("no")) as connect:
            self.nc("2308094", "23")
        self.assertEqual(connect.call_args[0][0], ("12.35.55.254", 23))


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

    def test_decoder_across_chunks(self):
        # Escapes split between reads, an escape before END, an unknown one
        stream = bytes.fromhex(ESCAPE_SLIP) + b"\xc0a\xdb\xc0b\xdbxc\xc0"
        dec = rtxctl.SlipDecoder()
        frames = []
        for i in range(len(stream)):
            frames += dec.feed(stream[i:i + 1])
        self.assertEqual(frames, [bytes.fromhex(ESCAPE_FRAME), b"a",
                                  b"bxc"])

    def test_bad_crc_rejected(self):
        frame = bytearray(bytes.fromhex(PING_FRAME))
        frame[-1] ^= 1
        self.assertIsNone(rtxctl.parse_frame(bytes(frame)))


class NetworkRadio(threading.Thread):
    """The radio's side of the host link over UDP, from the specification,
    with a host link that sends everything back."""

    PASSWORD = b"correct horse"

    def __init__(self, password=PASSWORD, answer=0, silent=False):
        super().__init__(daemon=True)
        self.password = password
        self.answer = answer        # Result of the login
        self.silent = silent
        self.received = []
        self.largest = 0
        self.last = None
        self.key = None
        self.counter = 0
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.bind(("127.0.0.1", 0))
        self.start()

    def run(self):
        while True:
            try:
                data, peer = self.socket.recvfrom(2048)
            except OSError:
                return
            if not data:
                return
            self.largest = max(self.largest, len(data))
            for answer in self.take(data):
                self.last = (answer, peer)
                self.socket.sendto(answer, peer)

    def mac(self, key, *parts):
        return hmac.digest(key, b"".join(parts), "sha256")

    def data(self, payload):
        self.counter += 1
        counter = struct.pack("<I", self.counter)
        return b"RL\x05" + counter \
            + self.mac(self.key, b"\x01", counter, payload)[:12] + payload

    def take(self, data):
        if self.silent:
            self.received.append(data)
            return []
        if data[:3] == b"RL\x01":
            self.nonces = data[3:] + os.urandom(16)
            return [b"RL\x02" + bytes([bool(self.password)]) + self.nonces]
        if data[:3] == b"RL\x03":
            self.key = self.mac(self.password, b"OpenRTX host link",
                                self.nonces)
            proof = self.mac(self.key, b"login")[:16]
            head = b"RL\x04" + bytes([self.answer or
                                      data != b"RL\x03" + self.nonces + proof])
            head += self.nonces[:16]
            if head[3]:
                return [head + bytes([30])]
            return [head + self.mac(self.key, b"welcome")[:16]]
        assert data[7:19] == self.mac(self.key, b"\0", data[3:7],
                                      data[19:])[:12]
        self.received.append(data[19:])
        return [self.data(data[19:])]

    def close(self):
        self.socket.sendto(b"", self.socket.getsockname())
        self.join()
        self.socket.close()


class Udp(unittest.TestCase):
    def open(self, radio, password="correct horse"):
        self.addCleanup(radio.close)
        env = {"OPENRTX_PASSWORD": password} if password else {}
        with unittest.mock.patch.object(rtxctl, "HOSTLINK_UDP_PORT",
                                        radio.socket.getsockname()[1]), \
                unittest.mock.patch.object(rtxctl.UdpPort, "LOGIN_TIMEOUT_S",
                                           0.05), \
                unittest.mock.patch.object(rtxctl.sys, "stdin", None), \
                unittest.mock.patch.dict(os.environ, env):
            port = rtxctl.open_port("udp:127.0.0.1")
        self.addCleanup(port.close)
        port.socket.settimeout(2)
        return port

    def test_session(self):
        radio = NetworkRadio()
        port = self.open(radio)
        data = bytes(range(250)) * 4
        port.write(data)
        self.assertEqual(b"".join(port.read() for _ in range(3)), data)
        self.assertEqual(b"".join(radio.received), data)
        self.assertLessEqual(radio.largest, 472)

    def test_only_the_radio_is_believed(self):
        radio = NetworkRadio()
        port = self.open(radio)
        port.write(b"abc")
        self.assertEqual(port.read(), b"abc")
        radio.socket.sendto(*radio.last)            # Repeated
        self.assertEqual(port.read(), b"")
        forged = bytearray(radio.data(b"evil"))
        forged[-1] ^= 1
        radio.socket.sendto(bytes(forged), radio.last[1])
        self.assertEqual(port.read(), b"")
        radio.socket.sendto(b"RL\x06", radio.last[1])
        self.assertRaisesRegex(OSError, "ended", port.read)

    def test_keepalive(self):
        radio = NetworkRadio()
        port = self.open(radio)
        port.last_sent -= port.KEEPALIVE_S + 1
        self.assertEqual(port.read(), b"")
        self.assertEqual(radio.received, [b""])

    def test_refused_logins(self):
        for radio, password, text in (
                (NetworkRadio(), "wrong horse", "wrong network password"),
                (NetworkRadio(answer=2), "correct horse", "in 30 s"),
                (NetworkRadio(), None, "OPENRTX_PASSWORD")):
            with unittest.mock.patch.dict(os.environ):
                os.environ.pop("OPENRTX_PASSWORD", None)
                self.assertRaisesRegex(rtxctl.LinkError, text, self.open,
                                       radio, password)

    def test_password_file(self):
        with tempfile.NamedTemporaryFile("w") as file:
            file.write("from a file\n")
            file.flush()
            with unittest.mock.patch.dict(
                    os.environ, {"OPENRTX_PASSWORD_FILE": file.name}):
                os.environ.pop("OPENRTX_PASSWORD", None)
                self.assertEqual(rtxctl.network_password(), "from a file")

    def test_no_password_on_the_radio(self):
        port = self.open(NetworkRadio(password=b""))
        self.assertIn("no network password", port.refusal)

    def test_older_firmware(self):
        radio = NetworkRadio(silent=True)
        port = self.open(radio)
        port.write(b"\xc0abc")
        port.socket.settimeout(0.05)
        self.assertEqual(port.read(), b"")
        radio.socket.sendto(b"\xc0def", port.socket.getsockname())
        port.socket.settimeout(2)
        self.assertEqual(port.read(), b"\xc0def")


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

    OWN = 2308092

    @staticmethod
    def packet(dst, size=20):
        header = bytearray(size)
        header[0] = 0x45
        header[16:20] = bytes([12]) + dst.to_bytes(3, "big")
        return bytes(header)

    @staticmethod
    def bridge(link=None, **options):
        return rtxctl.TunBridge(link, IpOverDmr.OWN, **options)

    def test_only_radios_and_named_groups_are_sent_to(self):
        bridge = self.bridge(groups=[91])
        self.assertEqual(bridge.destination(self.packet(1234)), (1234, False))
        self.assertEqual(bridge.destination(self.packet(91)), (91, True))
        for dst in (0, self.OWN, 0xFFFFFF, 0xFFFFFE):
            self.assertIsNone(bridge.destination(self.packet(dst)))
        multicast = bytearray(self.packet(1))
        multicast[16:20] = bytes([224, 0, 0, 251])
        self.assertIsNone(bridge.destination(bytes(multicast)))
        self.assertIsNone(bridge.destination(self.packet(1, 501)))
        self.assertIsNone(bridge.destination(b"\x60" + bytes(39)))
        self.assertIsNone(self.bridge(rx_only=True).destination(
            self.packet(1234)))

    def test_full_queue_drops(self):
        bridge = self.bridge(size=2)
        for _ in range(3):
            bridge.queue_packet(self.packet(1234))
        self.assertEqual((bridge.outgoing.qsize(), bridge.dropped), (2, 1))

    def test_waits_for_a_quiet_channel(self):
        link = FakeTunRadio([-60, -120, -60, -120, -120])
        bridge = self.bridge(link)
        bridge.queue_packet(self.packet(1234))
        with unittest.mock.patch("rtxctl.time.sleep"):
            bridge.send_next()
        self.assertEqual(link.levels, [])
        self.assertEqual(link.sent, [(1234, self.packet(1234), False)])

    def test_busy_channel_drops_the_packet(self):
        link = FakeTunRadio([-60])
        bridge = self.bridge(link, wait=0.001)
        bridge.queue_packet(self.packet(1234))
        with contextlib.redirect_stderr(io.StringIO()) as err:
            bridge.send_next()
        self.assertEqual((link.sent, bridge.dropped), ([], 1))
        self.assertIn("channel busy", err.getvalue())

    def test_flags(self):
        self.assertEqual(rtxctl.data_flags(True, False, None), 0x01)
        self.assertEqual(rtxctl.data_flags(False, True, None), 0x06)
        self.assertEqual(rtxctl.data_flags(False, True, "1"), 0x0A)
        self.assertEqual(rtxctl.data_flags_text(0x06), "rate 3/4, confirmed")
        self.assertEqual(rtxctl.data_flags_text(0x01), "rate 1/2")

    def test_received_packets(self):
        def event(src, dst, sap=rtxctl.SAP_IP, group=0):
            return struct.pack("<IIBB", src, dst, sap, group) + b"ip"

        bridge = self.bridge()
        self.assertEqual(bridge.packet_of(event(5, self.OWN)), b"ip")
        self.assertEqual(bridge.packet_of(event(5, 91, group=1)), b"ip")
        self.assertIsNone(bridge.packet_of(event(5, 6)))
        self.assertIsNone(bridge.packet_of(event(self.OWN, 91, group=1)))
        self.assertIsNone(bridge.packet_of(event(5, self.OWN, sap=10)))


class FakeTunRadio:
    """Signal levels heard one after another, the last one staying."""

    def __init__(self, levels):
        self.levels = levels
        self.level = 0
        self.sent = []

    def status(self):
        if self.levels:
            self.level = self.levels.pop(0)
        return {"rssi": self.level, "squelch": -100}

    def send_dmr_data(self, dst, data, sap, group, **options):
        self.sent.append((dst, data, group))


class FakePeerLink:
    """A radio whose peer answers every ping sent to it."""

    def __init__(self):
        self.events = queue.Queue()
        self.sent = []

    def status(self):
        return {"dmr_id": IpOverDmr.OWN, "rssi": -120, "squelch": -100}

    def set_events(self, mask):
        pass

    def send_dmr_data(self, dst, data, sap, group, **options):
        self.sent.append((dst, len(data), group))
        header = (data[0] & 0x0F) * 4
        if data[9] != 1 or data[header] != 8:
            return  # No ICMP echo request
        reply = bytearray(data)
        reply[12:16], reply[16:20] = data[16:20], data[12:16]
        reply[header] = 0
        checksum = int.from_bytes(data[header + 2:header + 4], "big") + 0x0800
        checksum = (checksum & 0xFFFF) + (checksum >> 16)
        reply[header + 2:header + 4] = checksum.to_bytes(2, "big")
        self.events.put(rtxctl.Event(
            rtxctl.EVT_DMR_DATA,
            struct.pack("<IIBB", dst, IpOverDmr.OWN, sap, 0) + reply))


def tun_ping_child():
    """Ping through a real TUN interface; runs in its own network namespace
    and prints the outcome as JSON."""
    link = FakePeerLink()
    args = argparse.Namespace(name="dmr0", queue=8, group=[], rx_only=False,
                              wait=5, confirmed=False, rate=None)
    threading.Thread(target=rtxctl.cmd_tun, args=(link, args),
                     daemon=True).start()
    state = Path("/sys/class/net/dmr0/operstate")
    end = time.monotonic() + 5
    while not state.exists() or state.read_text().strip() == "down":
        if time.monotonic() > end:
            break
        time.sleep(0.05)

    def ping(*options):
        return subprocess.run(["ping", "-c", "1", "-W", "3", *options],
                              stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL).returncode

    small = ping("12.0.4.210")
    full = ping("-s", str(rtxctl.DMR_DATA_MTU - 28), "12.0.4.210")
    broadcast = ping("-b", "12.255.255.255")
    print(json.dumps({"small": small, "full": full, "broadcast": broadcast,
                      "sent": link.sent}))
    sys.stdout.flush()
    os._exit(0)


class TunDriver(unittest.TestCase):
    """The kernel's TUN driver, without root: in a user namespace."""

    def test_ping(self):
        namespace = ["unshare", "-rn"]
        try:
            subprocess.run([*namespace, "test", "-w", "/dev/net/tun"],
                           check=True, capture_output=True)
            subprocess.run(["ping", "-V"], check=True, capture_output=True)
            subprocess.run(["ip", "-V"], check=True, capture_output=True)
        except (OSError, subprocess.CalledProcessError):
            self.skipTest("no user namespace, TUN device, ping or ip")
        out = subprocess.run(
            [*namespace, sys.executable, __file__, "--tun-ping-child"],
            capture_output=True, text=True, timeout=30)
        self.assertTrue(out.stdout, out.stderr)
        result = json.loads(out.stdout)
        self.assertEqual((result["small"], result["full"]), (0, 0))
        self.assertNotEqual(result["broadcast"], 0)
        self.assertEqual(result["sent"],
                         [[1234, 84, False],
                          [1234, rtxctl.DMR_DATA_MTU, False]])

    def test_old_firmware_is_refused(self):
        link = FakePeerLink()
        link.status = lambda: {"dmr_id": 5, "rssi": -120}
        args = argparse.Namespace(rx_only=False, wait=10)
        with self.assertRaisesRegex(rtxctl.LinkError, "squelch"):
            rtxctl.cmd_tun(link, args)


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


class FakeSendRadio:
    def __init__(self) -> None:
        self.sent: list = []

    def command(self, cmd, payload=b"", timeout=0.5):
        assert cmd == rtxctl.CMD_SEND_SMS
        self.sent.append(payload)
        return b""


class TextSends(unittest.TestCase):
    def test_rtty_id_and_upper_case_text(self):
        radio = FakeSendRadio()
        rtxctl.cmd_rtty(radio, argparse.Namespace(id=1234, text="cq de om0"))
        self.assertEqual(radio.sent, [struct.pack("<BI", 1, 1234)
                                      + b"CQ DE OM0"])

    def test_rtty_rejects_long_text_and_id(self):
        radio = FakeSendRadio()
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.cmd_rtty(radio, argparse.Namespace(id=1, text="X" * 21))
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.cmd_rtty(radio, argparse.Namespace(id=1 << 24, text="X"))
        self.assertEqual(radio.sent, [])

    def test_mesh_id_and_text(self):
        radio = FakeSendRadio()
        rtxctl.cmd_mesh(radio, argparse.Namespace(id="16777215",
                                                  text="Hi"))
        self.assertEqual(radio.sent, [struct.pack("<BI", 13, 0xFFFFFF)
                                      + b"Hi"])

    def test_mesh_rejects_long_text_and_id(self):
        radio = FakeSendRadio()
        for station, text in (("1", "X" * 33), ("1", ""), ("0", "X"),
                              ("16777216", "X"), ("", "X"),
                              ("OK1ABCDEFG", "X")):
            with self.assertRaises(rtxctl.LinkError):
                rtxctl.cmd_mesh(radio, argparse.Namespace(id=station,
                                                          text=text))
        self.assertEqual(radio.sent, [])

    def test_mesh_to_a_callsign(self):
        radio = FakeSendRadio()
        rtxctl.cmd_mesh(radio, argparse.Namespace(id="ok1abc", text="Hi"))
        self.assertEqual(radio.sent, [struct.pack("<BI", 13, 0)
                                      + b"OK1ABC\0Hi"])

    def test_mesh_says_who_is_unknown(self):
        for status, words in ((rtxctl.ENOENT, "no contact"),
                              (rtxctl.EEXIST, "several")):
            radio = unittest.mock.Mock()
            radio.command.side_effect = rtxctl.LinkError("x", status)
            with self.assertRaisesRegex(rtxctl.LinkError, words):
                rtxctl.cmd_mesh(radio, argparse.Namespace(id="OK1ABC",
                                                          text="Hi"))

    def test_aprs_addressee_nul_text(self):
        radio = FakeSendRadio()
        rtxctl.cmd_aprs(radio, argparse.Namespace(addressee="om0abc-7",
                                                  text="Hi 73"))
        self.assertEqual(radio.sent, [struct.pack("<BI", 3, 0)
                                      + b"OM0ABC-7\0Hi 73"])

    def test_aprs_rejects_empty_text(self):
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.cmd_aprs(FakeSendRadio(),
                            argparse.Namespace(addressee="OM0ABC", text=""))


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


class FakeSstvRadio:
    """A 4 x 2 screen: pixel value y * 16 + x."""

    def __init__(self) -> None:
        self.settings = bytes([0, 1])

    def command(self, cmd, payload=b"", timeout=0.5):
        assert cmd == rtxctl.CMD_SSTV
        status = rtxctl.SSTV_STATUS.pack(
            rtxctl.SSTV_SHOWN | rtxctl.SSTV_SUPPORTED, 44, 3, 128, 127, b"M1")
        op = payload[0]
        if op == rtxctl.SSTV_OP_STATUS:
            return status
        if op == rtxctl.SSTV_OP_ROW:
            y = payload[1]
            return status + b"".join(struct.pack("<H", y * 16 + x)
                                     for x in range(4))
        if op == rtxctl.SSTV_OP_GET_SETTINGS:
            return self.settings
        if op == rtxctl.SSTV_OP_SET_SETTINGS:
            self.settings = payload[1:3]
            return b""
        raise AssertionError(op)


class Sstv(unittest.TestCase):
    def test_status(self):
        status = rtxctl.sstv_status(FakeSstvRadio())
        self.assertEqual((status.vis, status.pictures, status.rows,
                          status.last_row, status.mode),
                         (44, 3, 128, 127, "M1"))
        self.assertIn("M1 (VIS 44), ended, 128 rows", status.describe())

    def test_rows(self):
        _status, rows = rtxctl.sstv_picture(FakeSstvRadio(), 2)
        self.assertEqual(rows, [[0, 1, 2, 3], [16, 17, 18, 19]])

    def test_settings_round_trip(self):
        radio = FakeSstvRadio()
        self.assertEqual(rtxctl.sstv_settings(radio), (False, True))
        rtxctl.set_sstv_settings(radio, True, False)
        self.assertEqual(rtxctl.sstv_settings(radio), (True, False))

    def test_event_status(self):
        payload = bytes([rtxctl.SSTV_END]) + rtxctl.SSTV_STATUS.pack(
            rtxctl.SSTV_SUPPORTED, 95, 1, 120, 119, b"PD120")
        status = rtxctl.decode_sstv_status(payload[1:])
        self.assertEqual((status.mode, status.rows), ("PD120", 120))

    def test_unsupported_vis(self):
        status = rtxctl.decode_sstv_status(
            rtxctl.SSTV_STATUS.pack(0, 4, 1, 0, 0, b""))
        self.assertEqual(status.describe(), "last VIS code 4: no such mode")

    def test_rgb565_extremes(self):
        self.assertEqual(rtxctl.rgb565_to_rgb(0xFFFF), b"\xff\xff\xff")
        self.assertEqual(rtxctl.rgb565_to_rgb(0xF800), b"\xff\x00\x00")

    def test_png_decodes(self):
        png = rtxctl.png_bytes([[0xF800, 0x07E0], [0x001F, 0x0000]])
        self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
        width, height = struct.unpack(">II", png[16:24])
        self.assertEqual((width, height), (2, 2))
        idat = png.index(b"IDAT")
        size = struct.unpack(">I", png[idat - 4:idat])[0]
        raw = zlib.decompress(png[idat + 4:idat + 4 + size])
        self.assertEqual(raw, b"\0\xff\x00\x00\x00\xff\x00"
                              b"\0\x00\x00\xff\x00\x00\x00")


class FakeSstvSaverRadio(FakeSstvRadio):
    """SSTV settings with the picture saver, and the file system."""

    def __init__(self) -> None:
        super().__init__()
        self.settings = bytes([0, 1, 0, 2])
        self.fs = FakeFsRadio()

    def command(self, cmd, payload=b"", timeout=0.5):
        if cmd != rtxctl.CMD_SSTV:
            return self.fs.command(cmd, payload, timeout)
        if payload[0] == rtxctl.SSTV_OP_SET_SETTINGS:
            assert len(payload) in (3, 5)
            self.settings = payload[1:] + self.settings[len(payload) - 1:]
            return b""
        if payload[0] == rtxctl.SSTV_OP_SAVE_STATUS:
            return struct.pack("<BHHHH", 1, 7, 2, 0, 3)
        return super().command(cmd, payload, timeout)


def saved_bmp(width: int, height: int, rows: int) -> bytes:
    """A picture as the radio saves it, RGB565 top-down; rows of the
    height written, pixel value y * 16 + x."""
    header = (b"BM" + struct.pack("<IIIIiiHHIIiiII", 66 + 2 * width * height,
                                  0, 66, 40, width, -height, 1, 16, 3,
                                  2 * width * height, 2835, 2835, 0, 0)
              + struct.pack("<III", 0xF800, 0x07E0, 0x001F))
    pixels = b"".join(struct.pack("<H", y * 16 + x)
                      for y in range(rows) for x in range(width))
    return header + pixels


class SstvSaved(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.radio = FakeSstvSaverRadio()
        files = self.radio.fs.files
        files["/sstv"] = None
        files["/sstv/00002_20261224-1530_m1.bmp"] = bytearray(
            saved_bmp(4, 2, 2))
        files["/sstv/00010_pd120.bmp"] = bytearray(saved_bmp(4, 2, 1))
        files["/sstv/notes.txt"] = bytearray(b"kept")

    def tearDown(self):
        self.tmp.cleanup()

    def save_args(self, file, saved):
        return argparse.Namespace(file=file, saved=saved, wait=False,
                                  force=False, height=128)

    def test_header_matches_the_radio(self):
        self.assertEqual(len(saved_bmp(160, 128, 128)), 41026)

    def test_rows_top_down_and_short_file(self):
        rows = rtxctl.bmp_rows(saved_bmp(4, 2, 1))
        self.assertEqual(rows, [[0, 1, 2, 3], [0, 0, 0, 0]])

    def test_rows_bottom_up(self):
        data = bytearray(saved_bmp(4, 2, 2))
        data[22:26] = struct.pack("<i", 2)
        self.assertEqual(rtxctl.bmp_rows(bytes(data)),
                         [[16, 17, 18, 19], [0, 1, 2, 3]])

    def test_other_bitmaps_refused(self):
        data = bytearray(saved_bmp(4, 2, 2))
        data[28] = 24
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.bmp_rows(bytes(data))
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.bmp_rows(b"GIF89a" + bytes(80))

    def test_list_newest_first(self):
        names = [e.name for e in rtxctl.sstv_saved(self.radio)]
        self.assertEqual(names, ["00010_pd120.bmp",
                                 "00002_20261224-1530_m1.bmp"])
        self.assertEqual(rtxctl.sstv_saved(FakeFsRadio()), [])

    def test_pull_latest_as_png(self):
        out = Path(self.tmp.name) / "latest.png"
        with contextlib.redirect_stdout(io.StringIO()):
            rtxctl.cmd_sstv_save(self.radio, self.save_args(str(out),
                                                            "latest"))
        png = out.read_bytes()
        self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(struct.unpack(">II", png[16:24]), (4, 2))

    def test_pull_by_name_as_bmp(self):
        out = Path(self.tmp.name) / "m1.bmp"
        with contextlib.redirect_stdout(io.StringIO()):
            rtxctl.cmd_sstv_save(self.radio, self.save_args(
                str(out), "00002_20261224-1530_m1.bmp"))
        self.assertEqual(out.read_bytes(), saved_bmp(4, 2, 2))
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.cmd_sstv_save(self.radio, self.save_args(
                str(out), "notes.txt"))

    def test_pull_all(self):
        out = Path(self.tmp.name) / "all"
        with contextlib.redirect_stdout(io.StringIO()):
            rtxctl.cmd_sstv_save(self.radio, self.save_args(str(out), "all"))
        self.assertEqual(sorted(p.name for p in out.iterdir()),
                         ["00002_20261224-1530_m1.bmp", "00010_pd120.bmp"])

    def test_delete_all_leaves_other_files(self):
        with contextlib.redirect_stdout(io.StringIO()):
            rtxctl.cmd_sstv_delete(self.radio, argparse.Namespace(name="all"))
        self.assertEqual(sorted(self.radio.fs.files),
                         ["/", "/sstv", "/sstv/notes.txt"])

    def test_saver_settings(self):
        self.assertEqual(rtxctl.sstv_saver_settings(self.radio), ("off", 20))
        self.assertIsNone(rtxctl.sstv_saver_settings(FakeSstvRadio()))
        args = argparse.Namespace(speaker=None, source=None, save="full",
                                  keep=None)
        with contextlib.redirect_stdout(io.StringIO()) as out:
            rtxctl.cmd_sstv_settings(self.radio, args)
        self.assertEqual(self.radio.settings, bytes([0, 1, 2, 2]))
        self.assertIn("save full, keep 20", out.getvalue())

        # Two bytes leave the saver settings alone
        rtxctl.set_sstv_settings(self.radio, True, False)
        self.assertEqual(self.radio.settings, bytes([1, 0, 2, 2]))

    def test_saver_settings_refused_without_saver(self):
        args = argparse.Namespace(speaker=None, source=None, save="on",
                                  keep=None)
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.cmd_sstv_settings(FakeSstvRadio(), args)

    def test_save_status(self):
        status = rtxctl.sstv_save_status(self.radio)
        self.assertEqual((status.busy, status.saved, status.dropped_rows),
                         (True, 7, 3))
        self.assertIn("7 saved, 2 too short", status.describe())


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


class FakePort:
    """The serial port of a Link, with a radio behind it: commands are
    answered in order, as the radio answers what waits in its USB buffer.
    drop lists sequence numbers whose response is lost once."""

    def __init__(self, radio) -> None:
        self.radio = radio
        self.decoder = rtxctl.SlipDecoder()
        self.out: "queue.Queue[bytes]" = queue.Queue()
        self.waiting = 0       # Encoded bytes not answered yet
        self.most_waiting = 0
        self.drop: set = set()

    def write(self, data: bytes) -> None:
        self.waiting += len(data)
        self.most_waiting = max(self.most_waiting, self.waiting)
        for frame in self.decoder.feed(data):
            cmd, seq, payload = rtxctl.parse_frame(frame)
            try:
                status, resp = 0, self.radio.command(cmd, payload)
            except rtxctl.LinkError as err:
                status, resp = err.status, b""
            self.waiting = 0
            if seq in self.drop:
                self.drop.discard(seq)
                continue
            body = struct.pack("b", status) + resp
            self.out.put(rtxctl.slip_encode(rtxctl.build_frame(
                cmd | rtxctl.RESPONSE, seq, body)))

    def read(self) -> bytes:
        try:
            return self.out.get(timeout=0.01)
        except queue.Empty:
            return b""

    def close(self) -> None:
        pass


class FakeLink(rtxctl.Link):
    """A Link over FakePort, with a short timeout for the lost responses."""

    TIMEOUT_S = 0.05

    def __init__(self, radio) -> None:
        port = FakePort(radio)
        original = rtxctl.Port
        rtxctl.Port = lambda _path: port
        try:
            super().__init__("fake")
        finally:
            rtxctl.Port = original
        self.seq = 0  # Known numbers for drop

    def pipeline(self, cmd, payloads, timeout=TIMEOUT_S):
        return super().pipeline(cmd, payloads, timeout)

    def close(self) -> None:
        self.running = False
        self.reader.join(timeout=1)


class Screenshot(unittest.TestCase):
    class ScreenLink:
        """Sends a 16x2 black and white screen, one row an event."""

        def __init__(self, rows: int) -> None:
            self.events = queue.Queue()
            self.rows = rows
            self.masks = []

        def set_events(self, mask: int) -> None:
            self.masks.append(mask)

        def command(self, cmd: int, _payload: bytes = b"") -> bytes:
            for y in range(self.rows):
                self.events.put(rtxctl.Event(
                    rtxctl.EVT_SCREEN,
                    struct.pack("<BHHHB", rtxctl.SCREEN_BW, 16, 2, y, 1)
                    + bytes([1 << y, 0])))
            return b""

    def test_rows(self):
        link = self.ScreenLink(2)
        rows = rtxctl.read_screen(link)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[1][:3], [0xFFFF, 0, 0xFFFF])
        self.assertEqual(link.masks[-1], 0)

    def test_missing_row(self):
        link = self.ScreenLink(1)
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.read_screen(link, 0.2)
        self.assertEqual(link.masks[-1], 0)


class Pipeline(unittest.TestCase):
    def setUp(self):
        self.radio = FakeNorRadio(256 * FakeNorRadio.SECTOR)
        self.radio.flash[:] = bytes(i * 13 & 0xFF
                                    for i in range(len(self.radio.flash)))
        self.link = FakeLink(self.radio)

    def tearDown(self):
        self.link.close()

    def test_read_in_order_within_the_buffer(self):
        data = rtxctl.nvm_read(self.link, 0, 100, 300000)
        self.assertEqual(data, bytes(self.radio.flash[100:300100]))
        self.assertLessEqual(self.link.port.most_waiting,
                             rtxctl.Link.PIPELINE_BYTES)

    def test_lost_responses_sent_again(self):
        self.link.port.drop = {3, 4, 20}
        data = rtxctl.nvm_read(self.link, 0, 0, 64 * 1024)
        self.assertEqual(data, bytes(self.radio.flash[:64 * 1024]))

    def test_once_is_not_sent_again(self):
        seen = []
        self.radio.command = lambda cmd, payload: seen.append(cmd) or b""
        self.link.port.drop = {1, 2}
        with self.assertRaises(rtxctl.LinkError):
            self.link.command(rtxctl.CMD_CONFIG, b"\x02\x02", timeout=0.05,
                              once=True)
        self.assertEqual(len(seen), 1)
        self.link.command(rtxctl.CMD_CONFIG, b"\x02\x02", timeout=0.05)
        self.assertEqual(len(seen), 3)

    def test_error_status_raised(self):
        original = self.radio.command

        def past_end(cmd, payload=b"", timeout=0.5):
            if struct.unpack("<I", payload[1:5])[0] >= 2048:
                raise rtxctl.LinkError("fake", -rtxctl.EINVAL)
            return original(cmd, payload, timeout)

        self.radio.command = past_end
        with self.assertRaises(rtxctl.LinkError) as ctx:
            rtxctl.nvm_read(self.link, 0, 0, 8192)
        self.assertEqual(ctx.exception.status, -rtxctl.EINVAL)

    def test_no_radio(self):
        self.link.port.write = lambda data: None
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.nvm_read(self.link, 0, 0, 4096)

    def test_restore_pipelines_the_writes(self):
        area = rtxctl.nvm_areas(self.link)[0]
        image = bytes(b ^ 0x5A for b in self.radio.flash)
        written, skipped = rtxctl.nvm_restore_area(self.link, area, image,
                                                   no_report)
        self.assertEqual((written, skipped), (256, 0))
        self.assertEqual(self.radio.flash, image)
        self.assertLessEqual(self.link.port.most_waiting,
                             rtxctl.Link.PIPELINE_BYTES)


class Verify(unittest.TestCase):
    def test_ranges(self):
        a = bytes(10000)
        b = bytearray(a)
        b[5] = b[6] = b[9000] = 1
        self.assertEqual(rtxctl.differing_ranges(a, bytes(b)),
                         [(5, 7), (9000, 9001)])
        self.assertEqual(rtxctl.differing_ranges(a, a), [])
        self.assertEqual(rtxctl.format_ranges([(5, 7), (9000, 9001)]),
                         "0x000005-0x000006, 0x002328-0x002328")
        self.assertTrue(rtxctl.format_ranges([(i, i + 1) for i in
                                              range(0, 40, 2)])
                        .endswith("and 12 more"))

    def test_backup_reports_where_reads_differ(self):
        radio = FakeRadio()
        reads = {}
        original = radio.command

        def flaky(cmd, payload=b"", timeout=0.5):
            data = original(cmd, payload, timeout)
            if cmd == rtxctl.CMD_NVM_READ and payload[0] == 0:
                (offset,) = struct.unpack("<I", payload[1:5])
                reads[offset] = reads.get(offset, 0) + 1
                if offset == 8192 and reads[offset] == 2:
                    data = data[:3] + b"\x00" + data[4:]
            return data

        radio.command = flaky
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(rtxctl.LinkError) as ctx:
                backup(radio, tmp)
            self.assertIn("0x002003-0x002003", str(ctx.exception))
            self.assertFalse((Path(tmp) / rtxctl.MANIFEST).exists())

    def test_backup_over_the_pipeline(self):
        radio = FakeRadio()
        link = FakeLink(radio)
        try:
            with tempfile.TemporaryDirectory() as tmp:
                backup(link, tmp)
                files = sorted(Path(tmp).glob("0*.bin"))
                self.assertEqual(files[0].read_bytes(),
                                 bytes(radio.nvm.flash))
        finally:
            link.close()


STATUS_V1 = struct.pack("<BBIIhIBIBBIBIB", 1, 1, 145500000, 145500000, -90,
                        1000, 1, 0, 0, 0, 0, 0, 0, 0)


class Codes(unittest.TestCase):
    def test_command_codes_unique(self):
        codes = {k: v for k, v in vars(rtxctl).items()
                 if k.startswith("CMD_") and isinstance(v, int)}
        self.assertEqual(len(set(codes.values())), len(codes))

    def test_rssi_codes_follow_stacks(self):
        # MDUV380_HOSTLINK.md 3.3a: STACKS 0x0B, then the M3 commands
        self.assertEqual(rtxctl.CMD_STACKS, 0x0B)
        self.assertEqual(rtxctl.CMD_SET_RSSI_CAL, 0x0C)
        self.assertEqual(rtxctl.CMD_SET_SQUELCH, 0x0D)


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

    def test_scan_lists_round_trip(self):
        lists = [[], [5, 1, 65535], list(range(1, 33))]
        data = rtxctl.build_scan_lists(lists)
        self.assertEqual(len(data), 3 * 64)
        self.assertEqual(data[64:72], struct.pack("<4H", 5, 1, 65535, 0))
        self.assertEqual(rtxctl.parse_scan_lists(data), lists)
        for bad in ([0], [65536], list(range(1, 34))):
            with self.assertRaises(rtxctl.LinkError):
                rtxctl.build_scan_lists([bad])

    def test_scan_list_written(self):
        radio = FakeFsRadio()
        args = rtxctl.build_parser().parse_args(
            ["scan", "list", "2", "3", "1"])
        with contextlib.redirect_stdout(io.StringIO()) as out:
            args.func(radio, args)
        self.assertEqual(out.getvalue(), "scan list 2: 3 1\n")
        self.assertEqual(
            rtxctl.parse_scan_lists(bytes(radio.files[rtxctl.SCAN_LISTS])),
            [[], [3, 1]])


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

    def test_converter(self):
        rssi = struct.pack("<hbbb", -95, -110, 5, -3)
        self.assertEqual(rtxctl.parse_status(STATUS_V1 + rssi)["converter"], 0)
        st = rtxctl.parse_status(STATUS_V1 + rssi + struct.pack("<i",
                                                                -1250000))
        self.assertEqual(st["converter"], -125_000_000)
        self.assertEqual(st["offset_uhf"], -3)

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


class Addresses(unittest.TestCase):
    class Radio:
        ROWS = [b"At the cable:\0", b"Radio\x0010.184.255.1"]

        def command(self, cmd, arg=b""):
            assert (cmd, arg[0]) == (rtxctl.CMD_NET, 5)
            if arg[1] >= len(self.ROWS):
                raise rtxctl.LinkError("no row", -rtxctl.ENOENT)
            return self.ROWS[arg[1]]

    def test_rows_until_the_radio_has_no_more(self):
        self.assertEqual(rtxctl.net_addresses(self.Radio()),
                         [("At the cable:", ""), ("Radio", "10.184.255.1")])

    def test_a_radio_without_the_list(self):
        old = self.Radio()
        old.ROWS = []
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.net_addresses(old)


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

    def test_status_list(self):
        st = rtxctl.parse_dual_status(self.STATUS + b"\x0c\x00")
        self.assertEqual(st["listed"], 12)
        self.assertIn("receiving channel 12 of the list",
                      rtxctl.format_dual_status(st))
        self.assertEqual(rtxctl.parse_dual_status(self.STATUS)["listed"], 0)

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

class FakeFsRadio:
    """The file system commands over a dictionary: path to bytes for files,
    path to None for directories. Responses are cut at FS_READ_MAX bytes,
    as on the radio."""

    def __init__(self) -> None:
        self.files = {"/": None}
        self.mounted = True
        self.formats = 0
        self.writes = []
        self.lose_response = set()  # write offsets answered once, then lost
        self.removed = []  # paths removed, in order

    def _check(self, path: bytes) -> str:
        assert path.startswith(b"/") and len(path) <= rtxctl.FS_PATH_MAX
        return path.decode()

    def _parent(self, path: str) -> str:
        return path.rsplit("/", 1)[0] or "/"

    def _err(self, errno: int):
        return rtxctl.LinkError("fake", -errno)

    def command(self, cmd, payload=b"", timeout=0.5):
        if cmd == rtxctl.CMD_FS_FORMAT:
            if payload != rtxctl.FS_FORMAT_WORD:
                raise self._err(rtxctl.EINVAL)
            self.files = {"/": None}
            self.mounted = True
            self.formats += 1
            return b""
        if not self.mounted:
            raise self._err(rtxctl.ENODEV)
        if cmd == rtxctl.CMD_FS_INFO:
            return struct.pack("<III", 4096, 256, 2 + len(self.files))
        if cmd == rtxctl.CMD_FS_LIST:
            (first,) = struct.unpack("<H", payload[:2])
            path = self._check(payload[2:])
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            names = sorted(p for p in self.files
                           if p != "/" and self._parent(p) == path)
            out = b""
            for p in names[first:]:
                name = p.rsplit("/", 1)[1].encode()
                data = self.files[p]
                entry = struct.pack("<BIB", rtxctl.FS_TYPE_DIR if data is None
                                    else rtxctl.FS_TYPE_FILE,
                                    0 if data is None else len(data),
                                    len(name)) + name
                if len(out) + len(entry) > rtxctl.FS_READ_MAX:
                    break
                out += entry
            return out
        if cmd == rtxctl.CMD_FS_STAT:
            path = self._check(payload)
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            data = self.files[path]
            if data is None:
                return struct.pack("<BI", rtxctl.FS_TYPE_DIR, 0)
            return struct.pack("<BI", rtxctl.FS_TYPE_FILE, len(data))
        if cmd == rtxctl.CMD_FS_READ:
            offset, count = struct.unpack("<IH", payload[:6])
            assert 0 < count <= rtxctl.FS_READ_MAX
            path = self._check(payload[6:])
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            return bytes(self.files[path][offset:offset + count])
        if cmd == rtxctl.CMD_FS_WRITE:
            offset, path_len = struct.unpack("<IB", payload[:5])
            path = self._check(payload[5:5 + path_len])
            data = payload[5 + path_len:]
            assert len(data) <= rtxctl.FS_WRITE_MAX
            if self._parent(path) not in self.files:
                raise self._err(rtxctl.ENOENT)
            if offset == 0:
                self.files[path] = bytearray()
            elif path not in self.files:
                raise self._err(rtxctl.ENOENT)
            elif len(self.files[path]) != offset:
                raise self._err(rtxctl.EINVAL)
            self.files[path] += data
            self.writes.append((path, offset))
            if offset in self.lose_response:
                self.lose_response.discard(offset)
                raise rtxctl.LinkError("no response from the radio")
            return b""
        if cmd == rtxctl.CMD_FS_RENAME:
            old, new = (self._check(p) for p in payload.split(b"\0"))
            if old not in self.files:
                raise self._err(rtxctl.ENOENT)
            self.files[new] = self.files.pop(old)
            return b""
        if cmd == rtxctl.CMD_FS_REMOVE:
            path = self._check(payload)
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            if any(self._parent(p) == path for p in self.files if p != "/"):
                raise self._err(39)
            del self.files[path]
            self.removed.append(path)
            return b""
        if cmd == rtxctl.CMD_FS_MKDIR:
            path = self._check(payload)
            if path in self.files:
                raise self._err(17)
            self.files[path] = None
            return b""
        raise AssertionError(cmd)


class RetryingFsRadio(FakeFsRadio):
    """A lost response: the link sends the command again, as Link.command
    does after its timeout."""

    def command(self, cmd, payload=b"", timeout=0.5):
        try:
            return super().command(cmd, payload, timeout)
        except rtxctl.LinkError as err:
            if err.status != 0:
                raise
            return super().command(cmd, payload, timeout)


class Files(unittest.TestCase):
    def test_list_over_several_responses(self):
        radio = FakeFsRadio()
        for i in range(40):
            radio.files[f"/file_with_a_long_name_{i:04d}.txt"] = b"x" * i
        radio.files["/log"] = None
        entries = rtxctl.fs_list(radio, "/")
        self.assertEqual(len(entries), 41)
        log = next(e for e in entries if e.name == "log")
        self.assertTrue(log.is_dir)
        sizes = {e.name: e.size for e in entries if not e.is_dir}
        self.assertEqual(sizes["file_with_a_long_name_0039.txt"], 39)

    def test_get_in_chunks(self):
        radio = FakeFsRadio()
        data = bytes(i & 0xFF for i in range(3 * rtxctl.FS_READ_MAX))
        radio.files["/big.bin"] = bytearray(data)
        self.assertEqual(rtxctl.fs_read(radio, "/big.bin"), data)
        radio.files["/empty"] = bytearray()
        self.assertEqual(rtxctl.fs_read(radio, "/empty"), b"")

    def test_put_through_a_temporary_name(self):
        radio = FakeFsRadio()
        radio.files["/notes.txt"] = bytearray(b"old")
        data = bytes(range(256)) * 3 + b"end"
        rtxctl.fs_put(radio, "/notes.txt", data)
        self.assertEqual(bytes(radio.files["/notes.txt"]), data)
        self.assertNotIn("/notes.txt~", radio.files)
        self.assertEqual([w[0] for w in radio.writes],
                         ["/notes.txt~"] * 4)
        self.assertEqual([w[1] for w in radio.writes], [0, 256, 512, 768])

    def test_put_empty_file(self):
        radio = FakeFsRadio()
        rtxctl.fs_put(radio, "/empty", b"")
        self.assertEqual(radio.files["/empty"], bytearray())

    def test_voice_installs_both_files(self):
        radio = FakeFsRadio()
        args = rtxctl.build_parser().parse_args(["voice"])
        with contextlib.redirect_stdout(io.StringIO()):
            args.func(radio, args)
        for local, remote in rtxctl.VOICE_FILES:
            data = (args.dir / local).read_bytes()
            self.assertEqual(bytes(radio.files[remote]), data)

    def test_put_survives_a_lost_response(self):
        radio = RetryingFsRadio()
        radio.lose_response = {256}
        data = bytes(700)
        rtxctl.fs_put(radio, "/a.bin", data)
        self.assertEqual(bytes(radio.files["/a.bin"]), data)

    def test_cut_transfer_keeps_the_old_file(self):
        radio = FakeFsRadio()
        radio.files["/notes.txt"] = bytearray(b"good")
        radio.lose_response = {256}
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.fs_put(radio, "/notes.txt", bytes(700))
        self.assertEqual(bytes(radio.files["/notes.txt"]), b"good")

    def test_paths_checked(self):
        radio = FakeFsRadio()
        for bad in ("relative", "/" + "a" * rtxctl.FS_PATH_MAX, "/a\0b"):
            with self.assertRaises(rtxctl.LinkError):
                rtxctl.fs_stat(radio, bad)

    def test_rm_recursive_depth_first(self):
        radio = FakeFsRadio()
        radio.files["/keep"] = bytearray(b"k")
        radio.files["/d"] = None
        radio.files["/d/a"] = bytearray(b"a")
        radio.files["/d/sub"] = None
        radio.files["/d/sub/b"] = bytearray(b"b")
        radio.files["/d/sub/deeper"] = None
        args = rtxctl.build_parser().parse_args(["rm", "-r", "/d"])
        args.func(radio, args)
        self.assertEqual(set(radio.files), {"/", "/keep"})
        self.assertEqual(radio.removed[-1], "/d")
        self.assertLess(radio.removed.index("/d/sub/b"),
                        radio.removed.index("/d/sub"))

    def test_rm_recursive_file_and_root(self):
        radio = FakeFsRadio()
        radio.files["/a"] = bytearray(b"a")
        self.assertEqual(rtxctl.fs_remove_tree(radio, "/a"), 1)
        self.assertNotIn("/a", radio.files)
        radio.files["/b"] = bytearray(b"b")
        for root in ("/", "//"):
            args = rtxctl.build_parser().parse_args(["rm", "-r", root])
            with self.assertRaises(rtxctl.LinkError):
                args.func(radio, args)
        self.assertIn("/b", radio.files)
        self.assertEqual(radio.removed, ["/a"])

    def test_rm_recursive_rejects_ambiguous_paths(self):
        radio = FakeFsRadio()
        radio.files["/keep"] = bytearray(b"safe")
        for path in ("/.", "/..", "/a/..", "/a//b"):
            with self.subTest(path=path), self.assertRaises(rtxctl.LinkError):
                rtxctl.fs_remove_tree(radio, path)
        self.assertIn("/keep", radio.files)
        self.assertEqual(radio.removed, [])

    def test_rm_recursive_rejects_invalid_entries_before_removal(self):
        radio = FakeFsRadio()
        radio.files.update({"/dir": None, "/dir/file": bytearray(b"safe")})
        original = rtxctl.fs_list
        try:
            rtxctl.fs_list = lambda link, path: [
                rtxctl.FsEntry("file", rtxctl.FS_TYPE_FILE, 4),
                rtxctl.FsEntry("../keep", rtxctl.FS_TYPE_FILE, 4)]
            with self.assertRaises(rtxctl.LinkError):
                rtxctl.fs_remove_tree(radio, "/dir")
        finally:
            rtxctl.fs_list = original
        self.assertIn("/dir/file", radio.files)
        self.assertEqual(radio.removed, [])

    def test_rm_without_r_keeps_a_full_directory(self):
        radio = FakeFsRadio()
        radio.files["/d"] = None
        radio.files["/d/a"] = bytearray(b"a")
        args = rtxctl.build_parser().parse_args(["rm", "/d"])
        with self.assertRaises(rtxctl.LinkError) as ctx:
            args.func(radio, args)
        self.assertEqual(ctx.exception.status, -39)
        self.assertIn("/d/a", radio.files)

    def test_format_needs_yes(self):
        radio = FakeFsRadio()
        radio.files["/a"] = bytearray(b"x")
        args = rtxctl.build_parser().parse_args(["fs-format"])
        with self.assertRaises(rtxctl.LinkError):
            args.func(radio, args)
        self.assertEqual(radio.formats, 0)
        args = rtxctl.build_parser().parse_args(["fs-format", "--yes"])
        args.func(radio, args)
        self.assertEqual(radio.formats, 1)
        self.assertEqual(radio.files, {"/": None})

    def test_log_without_previous(self):
        radio = FakeFsRadio()
        radio.files["/log"] = None
        radio.files["/log/current.txt"] = bytearray(b"    1.000 I fs: ok\n")
        args = rtxctl.build_parser().parse_args(["log", "--previous"])
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            args.func(radio, args)
        self.assertEqual(out.getvalue(), "    1.000 I fs: ok\n")

    def test_net_control(self):
        now = 1798743600  # 2026-12-31 19:00:00 UTC
        data = (b"number,station,state,time_utc,heard_utc\n"
                b"1,OM0ABC,traffic,2026-12-31 18:02:11,2026-12-31 18:20:45\n"
                b"2,OM0DEF,in,2026-12-31 18:05:00,2026-12-31 18:55:00\n"
                b"3,OM0GHI,left,2026-12-31 18:05:00,2026-12-31 18:05:00\n"
                b"4,OM0JKL,in,\n")
        lines = rtxctl.roll_lines(data, now, 30)
        self.assertEqual(len(lines), 4)
        self.assertIn("heard 39 min ago, QUIET", lines[0])
        self.assertTrue(lines[1].endswith("heard 5 min ago"))
        self.assertTrue(lines[2].endswith("18:05:00"))
        self.assertTrue(lines[3].endswith("in unknown"))

        radio = FakeFsRadio()
        args = rtxctl.build_parser().parse_args(["net-control"])
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            args.func(radio, args)
        self.assertEqual(out.getvalue(), "no net under way\n")

    def test_profile(self):
        radio = FakeFsRadio()
        radio.files["/config"] = None
        radio.files["/config/profiles"] = None
        radio.files["/config/profiles/home.ini"] = (
            b'; head\n\n[ui]\nbrightness = 20\n[radio]\nvox_level = 3\n'
            b'callsign = "A;B"\n')
        radio.files["/config/settings.ini"] = (
            b'[ui]\nbrightness = 100 ; 5..100\n[radio]\n'
            b'vox_level = 0 ; 0..9\ncallsign = "N0CALL" ; text\n'
            b'[vfo_a]\nbrightness = 7\n')
        names = ["brightness", "!vox_level", "!callsign"]
        sent = []
        plain = radio.command

        def command(cmd, payload=b"", timeout=0.5):
            if cmd != rtxctl.CMD_CONFIG:
                return plain(cmd, payload, timeout)
            sent.append(payload)
            if payload[0] == rtxctl.CONFIG_PROFILE_DIFF:
                first = struct.unpack("<H", payload[1:3])[0]
                # Two at a time
                return struct.pack("<H", 3) + "".join(
                    f"{n}\n" for n in names[first:first + 2]).encode()
            if payload[0] == rtxctl.CONFIG_PROFILE_LOAD:
                return struct.pack("<HHH", 1, 2, 0)
            return b"\x00"

        radio.command = command

        def run(*words):
            args = rtxctl.build_parser().parse_args(["profile", *words])
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                args.func(radio, args)
            return out.getvalue()

        self.assertEqual(run("list"), "home\n")
        self.assertEqual(run("diff", "home").splitlines(), [
            "  brightness: 100 -> 20", "! vox_level: 0 -> 3",
            '! callsign: "N0CALL" -> "A;B"',
            "! only with 'profile load --all'"])
        self.assertIn("2 left as they were", run("load", "home"))
        self.assertEqual(sent[-1], b"\x06\x00home")
        run("load", "home", "--all")
        self.assertEqual(sent[-1], b"\x06\x01home")
        run("save", "hike")
        self.assertEqual(sent[-1], b"\x05hike")
        run("rm", "home")
        self.assertEqual(run("list"), "no profiles\n")

    def test_zone_place(self):
        radio = FakeFsRadio()

        def run(*words):
            args = rtxctl.build_parser().parse_args(["zone-place", *words])
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                args.func(radio, args)
            return out.getvalue()

        self.assertEqual(run("list"), "no zone has a place\n")
        run("set", "Town, old", "48.1", "-17.25", "2.5")
        run("set", "Hills", "49", "20")
        self.assertEqual(bytes(radio.files["/config/zone_places.csv"]),
                         b"zone,lat,lon,radius_km\n"
                         b'"Town, old",48.100000,-17.250000,2.500\n'
                         b"Hills,49.000000,20.000000,10.000\n")
        self.assertIn("Town, old: 48.100000, -17.250000, 2.5 km", run("list"))
        run("rm", "Hills")
        self.assertNotIn("Hills", run("list"))
        for words in (["rm", "Hills"], ["set", "A", "91", "0"],
                      ["set", "A", "0", "0", "0.05"]):
            with self.assertRaises(rtxctl.LinkError):
                run(*words)

    def test_shortcut(self):
        radio = FakeFsRadio()

        def run(*words):
            args = rtxctl.build_parser().parse_args(["shortcut", *words])
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                args.func(radio, args)
            return out.getvalue()

        self.assertEqual(run("list"), "no shortcuts\n")
        run("set", "3", "menu", "Net control")
        run("set", "1", "script", "a,b")
        run("set", "3", "setting", "theme")
        self.assertEqual(bytes(radio.files["/config/shortcuts.txt"]),
                         b'# digit,kind,target\n1,script,"a,b"\n'
                         b"3,setting,theme\n")
        self.assertEqual(run("list"), "1  script   a,b\n3  setting  theme\n")
        run("clear", "1")
        self.assertEqual(run("list"), "3  setting  theme\n")
        with self.assertRaises(rtxctl.LinkError):
            run("set", "2", "menu", "x" * 32)

    def test_no_volume(self):
        radio = FakeFsRadio()
        radio.mounted = False
        with self.assertRaises(rtxctl.LinkError) as ctx:
            rtxctl.fs_list(radio, "/")
        self.assertEqual(ctx.exception.status, -rtxctl.ENODEV)
        self.assertIn("fs-format", rtxctl.status_text(-rtxctl.ENODEV))



USERDB_CSV = (
    "RADIO_ID,CALLSIGN,FIRST_NAME,LAST_NAME,CITY,STATE,COUNTRY\n"
    "2620002,DL1ABC,Jürgen,Muster,Berlin,,Germany\n"
    "2310001,OM1ABC,Bruno,X,Bratislava,,Slovakia\n"
    "2310001,OM1DUP,Duplicate,X,,,\n"
    "notanid,X,Y,,,,\n"
    "16777216,BIG,Too large,,,,\n"
    "2310003,OM3VERYLONGCALL,Maximilianus Augustus,,,,\n"
    "short\n"
)


class UserDb(unittest.TestCase):
    def test_parse_sorts_and_drops(self):
        users = rtxctl.userdb_parse_csv(USERDB_CSV)
        self.assertEqual([u[0] for u in users], [2310001, 2310003, 2620002])
        self.assertEqual(users[0][1:], ("OM1ABC", "Bruno"))

    def test_columns_in_any_order(self):
        text = "Name,Callsign,Radio_ID\nAnna,OM0AAA,2310009\n"
        self.assertEqual(rtxctl.userdb_parse_csv(text),
                         [(2310009, "OM0AAA", "Anna")])
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.userdb_parse_csv("ID,CALL\n1,X\n")

    def test_prefix_and_limit(self):
        users = rtxctl.userdb_parse_csv(USERDB_CSV, ["262"])
        self.assertEqual([u[0] for u in users], [2620002])
        users = rtxctl.userdb_parse_csv(USERDB_CSV, limit=1)
        self.assertEqual([u[0] for u in users], [2310001])

    def test_layout(self):
        users = rtxctl.userdb_parse_csv(USERDB_CSV)
        data = rtxctl.userdb_build(users)
        self.assertEqual(len(data), 16 + 3 * 24)
        magic, version, size, count, crc, reserved = struct.unpack(
            "<IHHIHH", data[:16])
        self.assertEqual(data[:4], b"OUDB")
        self.assertEqual((version, size, count, reserved), (1, 24, 3, 0))
        self.assertEqual(crc, binascii.crc_hqx(data[:12], 0))
        record = data[16 + 24:16 + 48]
        self.assertEqual(int.from_bytes(record[:3], "little"), 2310003)
        self.assertEqual(record[3:11], b"OM3VERYL")
        self.assertEqual(record[11:24], b"Maximilianus ")
        # Accents dropped for the radio's fonts, padded with NUL
        last = data[16 + 48:]
        self.assertEqual(last[11:24], b"Jurgen" + bytes(7))

    def test_crc_is_the_firmware_one(self):
        # crc_ccitt() of core/crc.c: CRC-16/XMODEM, check value 0x31C3
        self.assertEqual(binascii.crc_hqx(b"123456789", 0), 0x31C3)

    def test_import_over_the_file_system(self):
        radio = FakeFsRadio()
        data = rtxctl.userdb_build(rtxctl.userdb_parse_csv(USERDB_CSV))
        rtxctl.userdb_import(radio, data)
        self.assertEqual(bytes(radio.files["/db/users.bin"]), data)
        self.assertIsNone(radio.files["/db"])
        # Again, over the first one: /db exists already
        rtxctl.userdb_import(radio, data[:16 + 24])
        self.assertEqual(len(radio.files["/db/users.bin"]), 40)
        self.assertNotIn("/db/users.bin~", radio.files)

    def test_build_needs_no_radio(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "user.csv"
            out = Path(tmp) / "users.bin"
            src.write_text(USERDB_CSV, encoding="utf-8")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(rtxctl.main(["userdb-build", str(src),
                                              str(out), "--prefix", "231"]),
                                 0)
            self.assertEqual(len(out.read_bytes()), 16 + 2 * 24)


class FakeRadio:
    """A radio with NVM areas, a file system and a codeplug: the NVM and file
    commands go to FakeNorRadio and FakeFsRadio, CPS_READ to the records
    below. Slot 1 of the contacts and channels is unused, as on a TYT
    codeplug; zone 0 lists channels 2 and 0."""

    def __init__(self, name: bytes = b"MD-UV3x0") -> None:
        self.name = name
        self.nvm = FakeNorRadio(16 * FakeNorRadio.SECTOR)
        self.nvm.flash[:] = bytes(i * 7 & 0xFF for i in range(len(self.nvm.flash)))
        self.fs = FakeFsRadio()
        self.fs.mounted = False
        self.commands = []
        contact = bytearray(39)
        contact[:4] = b"TG 9"
        self.contacts = [bytes(contact), None, bytes(contact)]
        self.channels = []
        for i in range(3):
            ch = bytearray(94)
            if i != 1:
                ch[16:19] = f"Ch{i}".encode()
            self.channels.append(bytes(ch) if i != 1 else None)
        zone = bytearray(34 + 4 * rtxctl.CPS_ZONE_MAX)
        zone[:6] = b"Zone A"
        struct.pack_into("<H", zone, 32, 3)
        struct.pack_into(f"<{rtxctl.CPS_ZONE_MAX}i", zone, 34,
                         2, 0, 7, *([-1] * (rtxctl.CPS_ZONE_MAX - 3)))
        self.zones = [bytes(zone)]
        group = bytearray(1 + 4 * rtxctl.CPS_RXGROUP_MAX)
        group[0] = 2
        struct.pack_into("<II", group, 1, 91, 2308)
        self.groups = [bytes(group)]

    def _records(self, kind):
        return {1: self.contacts, 2: self.channels, 3: self.zones,
                4: self.groups}[kind]

    def command(self, cmd, payload=b"", timeout=0.5):
        self.commands.append(cmd)
        if cmd == rtxctl.CMD_PING:
            return struct.pack("<BH10s", 1, 0, self.name)
        if rtxctl.CMD_NVM_INFO <= cmd <= rtxctl.CMD_NVM_WRITE:
            return self.nvm.command(cmd, payload, timeout)
        if cmd == rtxctl.CMD_FS_UNMOUNT:
            if not self.fs.mounted:
                raise rtxctl.LinkError("fake", -rtxctl.ENODEV)
            self.fs.mounted = False
            return b""
        if cmd == rtxctl.CMD_CPS_READ:
            kind, first = struct.unpack("<BH", payload)
            size = {k[0]: k[1] for k in rtxctl.CPS_KINDS.values()}[kind]
            records = self._records(kind)
            base = 1 if kind == 4 else 0
            count = (rtxctl.CPS_READ_MAX - 1) // (1 + size)
            out = bytearray([count])
            for pos in range(first, first + count):
                i = pos - base
                rec = records[i] if 0 <= i < len(records) else None
                out += bytes([rec is not None]) + (rec or bytes(size))
            return bytes(out)
        return self.fs.command(cmd, payload, timeout)


def backup(radio, directory, verify=True):
    args = argparse.Namespace(dir=str(directory), verify=verify)
    with contextlib.redirect_stdout(io.StringIO()), \
            contextlib.redirect_stderr(io.StringIO()):
        rtxctl.cmd_backup(radio, args)


def run(radio, *argv):
    args = rtxctl.build_parser().parse_args(list(argv))
    with contextlib.redirect_stdout(io.StringIO()), \
            contextlib.redirect_stderr(io.StringIO()):
        args.func(radio, args)


class Migration(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        self.radio = FakeRadio()

    def tearDown(self):
        self.tmp.cleanup()

    def test_backup_check_accepts_a_fresh_verified_backup(self):
        backup(self.radio, self.dir)
        manifest = json.loads((self.dir / rtxctl.MANIFEST).read_text())
        self.assertTrue(manifest["verified"])
        rtxctl.check_backup(self.radio, self.dir)

    def test_backup_check_refusals(self):
        backup(self.radio, self.dir, verify=False)
        with self.assertRaisesRegex(rtxctl.LinkError, "--verify"):
            rtxctl.check_backup(self.radio, self.dir)

        backup(self.radio, self.dir)
        with self.assertRaisesRegex(rtxctl.LinkError, "minutes old"):
            rtxctl.check_backup(self.radio, self.dir,
                                now=time.time() + 2 * 3600)
        with self.assertRaisesRegex(rtxctl.LinkError, "is a OTHER"):
            rtxctl.check_backup(FakeRadio(b"OTHER"), self.dir)

        self.radio.nvm.flash[0] ^= 0xFF          # the flash changed since
        with self.assertRaisesRegex(rtxctl.LinkError, "differs"):
            rtxctl.check_backup(self.radio, self.dir)
        self.radio.nvm.flash[0] ^= 0xFF

        self.radio.nvm.calib = bytes(256)        # another unit
        with self.assertRaisesRegex(rtxctl.LinkError, "Cal. data 1"):
            rtxctl.check_backup(self.radio, self.dir)

        with self.assertRaisesRegex(rtxctl.LinkError, "no readable"):
            rtxctl.check_backup(self.radio, self.dir / "missing")

    def test_backup_file_checksum(self):
        backup(self.radio, self.dir)
        image = self.dir / "00-external_flash.bin"
        image.write_bytes(b"x" + image.read_bytes()[1:])
        with self.assertRaisesRegex(rtxctl.LinkError, "checksum"):
            rtxctl.check_backup(self.radio, self.dir)

    def test_export_keeps_indices(self):
        rtxc = rtxctl.rtxc_module()
        with contextlib.redirect_stderr(io.StringIO()):
            codeplug, groups, counts = rtxctl.export_codeplug(self.radio)
        self.assertEqual(counts, {"contact": 2, "channel": 2, "zone": 1,
                                  "rxgroup": 1})
        doc = rtxc.Codeplug.parse(codeplug)
        self.assertEqual(len(doc.contacts), 3)
        self.assertEqual(bytes(doc.contacts[1]), bytes(39))   # unused slot
        self.assertEqual(rtxc.channel_name(doc.channels[2]), "Ch2")
        self.assertEqual(doc.zones[0].name, "Zone A")
        self.assertEqual(doc.zones[0].channels, [2, 0])     # 7 is past the end
        self.assertEqual(len(groups), 4 * rtxctl.CPS_RXGROUP_MAX)
        self.assertEqual(struct.unpack_from("<III", groups), (91, 2308, 0))

    def test_migrate_needs_the_backup_and_yes(self):
        with self.assertRaises(rtxctl.LinkError):
            run(self.radio, "migrate", "--backup", str(self.dir))
        backup(self.radio, self.dir)
        with self.assertRaisesRegex(rtxctl.LinkError, "--yes"):
            run(self.radio, "migrate", "--backup", str(self.dir))
        self.assertEqual(self.radio.fs.formats, 0)
        self.assertTrue((self.dir / "codeplug.rtxc").exists())

        run(self.radio, "migrate", "--backup", str(self.dir), "--yes")
        files = self.radio.fs.files
        self.assertEqual(self.radio.fs.formats, 1)
        self.assertEqual(bytes(files[rtxctl.CPS_CODEPLUG]),
                         (self.dir / "codeplug.rtxc").read_bytes())
        self.assertEqual(bytes(files[rtxctl.CPS_RXGROUPS]),
                         (self.dir / "rxgroups.bin").read_bytes())
        with self.assertRaisesRegex(rtxctl.LinkError, "already migrated"):
            run(self.radio, "migrate", "--backup", str(self.dir), "--yes")

    def test_format_without_a_volume_needs_a_backup(self):
        with self.assertRaisesRegex(rtxctl.LinkError, "backup"):
            run(self.radio, "fs-format", "--yes")
        backup(self.radio, self.dir)
        run(self.radio, "fs-format", "--yes", "--backup", str(self.dir))
        self.assertEqual(self.radio.fs.formats, 1)

        emulator = FakeRadio(b"Linux")
        run(emulator, "fs-format", "--yes")
        self.assertEqual(emulator.fs.formats, 1)

    def test_restore_unmounts_first(self):
        backup(self.radio, self.dir)
        self.radio.fs.mounted = True
        run(self.radio, "restore", str(self.dir), "External flash", "--yes")
        self.assertIn(rtxctl.CMD_FS_UNMOUNT, self.radio.commands)
        self.assertFalse(self.radio.fs.mounted)


# Byte for byte as core/hostlink_log.c and core/hostlink_shift.c write them
LOG_TIME = (26 << 26) | (12 << 22) | (24 << 17) | (18 << 12) | (5 << 6) | 9
LOG_RX = struct.pack("<IIHBBbB9s9s", LOG_TIME, 433475000, 125, 2, 3, -87, 0,
                     b"OK1ABC", b"ALL")


class EventLog(unittest.TestCase):
    def test_time(self):
        self.assertEqual(rtxctl.log_time(LOG_TIME), "2026-12-24 18:05:09")
        self.assertEqual(rtxctl.log_time(0), "unknown time")

    def test_record(self):
        r = rtxctl.parse_log_record(LOG_RX)
        self.assertEqual((r["src"], r["dst"], r["rssi"]),
                         ("OK1ABC", "ALL", -87))
        text = rtxctl.log_record_text(r)
        self.assertIn("RX  M17", text)
        self.assertIn("12.5 s -87 dBm OK1ABC > ALL", text)

    def test_record_with_a_converter(self):
        marked = bytearray(LOG_RX)
        marked[7] |= 0x80
        r = rtxctl.parse_log_record(bytes(marked))
        self.assertEqual((r["freq"], r["converter"]), (433475000, True))
        self.assertIn("converter", rtxctl.log_record_text(r))
        self.assertNotIn("converter", rtxctl.log_record_text(
            rtxctl.parse_log_record(LOG_RX)))

    def test_average(self):
        r = rtxctl.parse_log_record(LOG_RX)
        self.assertIsNone(rtxctl.log_average(r))
        r["extra"] = 256 - 95
        self.assertIn("-87 dBm (average -95) OK1ABC", rtxctl.log_record_text(r))
        r["mode"] = next(k for k, v in rtxctl.MODE_NAMES.items() if v == "DMR")
        r["extra"] = 0x80 | (3 << 4) | 1
        self.assertEqual(rtxctl.log_average(r), -91)

    def test_records(self):
        recs = rtxctl.parse_log_records(bytes([2]) + LOG_RX + LOG_RX)
        self.assertEqual(len(recs), 2)

    def test_shift(self):
        st = rtxctl.parse_shift(struct.pack("<BBBIIIiI", 0, 1, 2, 145600000,
                                            145000000, 600000, -600000,
                                            600000))
        self.assertEqual((st["region"], st["auto"], st["direction"]),
                         (1, 1, 2))
        self.assertEqual(st["band_shift"], -600000)

    def test_tx_status(self):
        st = rtxctl.parse_tx_status(struct.pack("<BIIHBHB", 1, 4200, 10000,
                                                7400, 80, 60, 1))
        self.assertEqual((st["ms"], st["mw"], st["timer"]), (4200, 10000, 60))


M17_STATUS = struct.pack("<BBIIII10s10sBBB", 1, 1, 12, 2364, 3, 40,
                         b"OK1ABC", b"M17-USA A", 1, 2, 3)


class FileTransfer(unittest.TestCase):
    def test_packet_roundtrip(self):
        pkt = rtxctl.file_packet(rtxctl.FILE_DATA, 0xBEEF, 7, 9, b"abc")
        self.assertEqual(len(pkt), 11 + 3)
        self.assertEqual(rtxctl.parse_file_packet(pkt),
                         (rtxctl.FILE_DATA, 0xBEEF, 7, 9, b"abc"))
        bad = bytearray(pkt)
        bad[-1] ^= 1
        self.assertIsNone(rtxctl.parse_file_packet(bytes(bad)))
        self.assertIsNone(rtxctl.parse_file_packet(b"XF" + pkt[2:]))

    def test_names_and_counts(self):
        self.assertEqual(rtxctl.clean_file_name(b"a b/../c.txt"),
                         "a_b_.._c.txt")
        self.assertEqual(rtxctl.clean_file_name(b".hidden"), "_hidden")
        self.assertEqual(rtxctl.file_chunk_count(0), 1)
        self.assertEqual(rtxctl.file_chunk_count(240), 2)
        self.assertEqual(rtxctl.file_chunk_count(241), 3)

    def test_receive_start(self):
        body = b"x" * 500
        start = rtxctl.file_start_payload("My File.txt", body)
        rx = rtxctl.FileReceive(5, 1, 4, start)
        self.assertEqual(rx.name, "My_File.txt")
        self.assertEqual((rx.size, rx.crc), (500, zlib.crc32(body)))
        self.assertTrue(rx.valid_start())
        self.assertFalse(rtxctl.FileReceive(5, 1, 3, start).valid_start())

    def test_xfer_status(self):
        data = struct.pack("<BBHHBhII", 1, 0, 3, 8, 2, 0, 2308001, 6) + b"a.csv"
        st = rtxctl.parse_xfer_status(data)
        self.assertEqual((st["state"], st["direction"], st["chunk"],
                          st["count"], st["peer"], st["name"]),
                         ("active", "send", 3, 8, 2308001, "a.csv"))


    def test_error_text(self):
        def command(_cmd, _payload=b""):
            return struct.pack("<BBHHBhII", 3, 0, 3, 8, 2, -110, 1, 6) + b"a"
        link = unittest.mock.Mock(command=command)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rtxctl.cmd_xfer_status(link, None)
        self.assertIn("did not answer", out.getvalue())


INCLUDE = Path(__file__).resolve().parent.parent / "openrtx/include"


def header_enum(header: str, name: str, prefix: str) -> dict:
    """An enum of the firmware, its names without the prefix. It knows plain
    numbers and shifts, all that these headers use."""
    text = re.sub(r"/\*.*?\*/|//[^\n]*", "", (INCLUDE / header).read_text(),
                  flags=re.S)
    body = re.search(rf"enum {name}\s*{{(.*?)}}", text, re.S).group(1)
    values, value = {}, -1
    for item in filter(None, (part.strip() for part in body.split(","))):
        key, _, number = item.partition("=")
        base, _, shift = number.partition("<<")
        value = int(base, 0) << int(shift or "0", 0) if base else value + 1
        values[key.strip().removeprefix(prefix)] = value
    return values


class Headers(unittest.TestCase):
    """The numbers of the firmware against those of rtxctl.py: what is added
    to the host link and forgotten here fails."""

    CONSTANTS = (
        ("hostlink", "Cmd", "CMD"),
        ("hostlink", "Event", "EVT"),
        ("hostlink", "EventMask", "EVENTS"),
        ("hostlink", "DualOp", "DUAL"),
        ("hostlink", "C6000Op", "C6000"),
        ("hostlink_config", "ConfigOp", "CONFIG"),
        ("hostlink_kiss", "KissOp", "KISS"),
        ("hotspot", "HotspotOp", "HOTSPOT"),
        ("hotspot", "HotspotFlag", "HOTSPOT"),
        ("hostlink_net", "NetOp", "NET"),
        ("hostlink_net", "NetFlag", "NET"),
        ("hostlink_ook", "OokOp", "OOK"),
        ("hostlink_scan", "ScanOp", "SCAN"),
        ("hostlink_script", "ScriptOp", "SCRIPT"),
        ("hostlink_shift", "ShiftOp", "SHIFT"),
        ("hostlink_xfer", "XferOp", "XFER"),
    )
    TABLES = (
        ("hostlink_foxhunt", "FoxOp", "FOX", "FOX_OPS"),
        ("hostlink_log", "LogOp", "LOG", "LOG_OPS"),
        ("hostlink_m17", "M17Op", "M17", "M17_OPS"),
        ("hostlink_scope", "ScopeOp", "SCOPE", "SCOPE_OPS"),
    )

    def test_constants(self):
        for header, enum, prefix in self.CONSTANTS:
            values = header_enum(f"core/{header}.h", f"hostlink{enum}",
                                 "HOSTLINK_")
            self.assertTrue(values)
            for name, value in values.items():
                with self.subTest(name=name):
                    self.assertTrue(name.startswith(prefix + "_"))
                    self.assertEqual(getattr(rtxctl, name, None), value)

    def test_recorder(self):
        values = header_enum("core/hostlink_recorder.h",
                             "hostlinkRecorderOp", "HOSTLINK_RECORDER_")
        for name, value in values.items():
            self.assertEqual(getattr(rtxctl, "REC_" + name, None), value)

    def test_tables(self):
        for header, enum, prefix, table in self.TABLES:
            values = header_enum(f"core/{header}.h", f"hostlink{enum}",
                                 f"HOSTLINK_{prefix}_")
            self.assertEqual({name.lower().replace("_", "-"): value
                              for name, value in values.items()},
                             getattr(rtxctl, table))

    def test_errors(self):
        for name, value in header_enum("core/hostlink.h", "hostlinkStatus",
                                       "HOSTLINK_").items():
            if value:
                self.assertIn(f"({name})", rtxctl.status_text(-value))

    def test_modes(self):
        names = {value: name for name, value
                 in header_enum("rtx/rtx.h", "opmode", "OPMODE_").items()}
        names[17] = "ALL"  # As the setting is called, not OPMODE_DETECT
        self.assertEqual(rtxctl.MODE_NAMES, names)

    def test_transports(self):
        values = header_enum("protocols/data/sms_history.h", "sms_transport",
                             "SMS_TRANSPORT_").values()
        self.assertEqual(set(rtxctl.TRANSPORTS), set(values))


class M17Extras(unittest.TestCase):
    def test_status(self):
        st = rtxctl.parse_m17_status(M17_STATUS)
        self.assertEqual((st["heard"], st["dest"]), ("OK1ABC", "M17-USA A"))
        text = rtxctl.m17_status_text(st)
        self.assertIn("rx, locked, 12 frames", text)
        self.assertIn("now, 1000 ms; busy wait 10 s", text)

    def test_link_payload(self):
        self.assertEqual(rtxctl.m17_link_payload("link", "now", "m17-usa",
                                                 "a"), b"\x00\x01AM17-USA")
        self.assertEqual(rtxctl.m17_link_payload("echo", "ptt", None, None),
                         b"\x03\x00")
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.m17_link_payload("link", "now", None, "A")


class FakeKissRadio:
    """CMD_KISS as the radio answers it: SEND needs START and kiss_tx."""

    def __init__(self, tx_allowed: bool = True) -> None:
        self.tx_allowed = tx_allowed
        self.started = False
        self.sent: list = []

    def command(self, cmd, payload=b"", timeout=0.5):
        assert cmd == rtxctl.CMD_KISS
        op = payload[0]
        if op == rtxctl.KISS_START:
            self.started = True
        elif op == rtxctl.KISS_STOP:
            self.started = False
        elif op == rtxctl.KISS_SEND:
            if not (self.started and self.tx_allowed):
                raise rtxctl.LinkError("not in the right mode", -1)
            self.sent.append(payload[1:])
        elif op == rtxctl.KISS_STATUS:
            flags = rtxctl.KISS_STARTED * self.started
            flags |= rtxctl.KISS_TX_ALLOWED * self.tx_allowed
            return struct.pack("<BIII", flags, 0, 0, 0)
        return b""


# APRS > OM1ABC-7 via WIDE1-1*, UI, PID F0, no information
AX25 = bytes.fromhex("82a0a4a6404060" "9e9a628284866e" "ae928 88a6240e3"
                     .replace(" ", "") + "03f0")
# The same with FEND, FESC, their transposed forms and a flag in it
AX25_SPECIAL = AX25 + bytes([0x21, 0xC0, 0xDB, 0xDC, 0xDD, 0x7E])


class Kiss(unittest.TestCase):
    def test_escape(self):
        self.assertEqual(rtxctl.kiss_escape(b"a\xc0b\xdbc"),
                         b"a\xdb\xdcb\xdb\xddc")
        self.assertEqual(rtxctl.kiss_frame(b"\xc0"),
                         b"\xc0\x00\xdb\xdc\xc0")
        self.assertEqual(rtxctl.kiss_frame(b"x", port=2), b"\xc0\x20x\xc0")

    def test_round_trip(self):
        dec = rtxctl.KissDecoder()
        frames = dec.feed(rtxctl.kiss_frame(AX25_SPECIAL))
        self.assertEqual(frames, [b"\x00" + AX25_SPECIAL])
        self.assertEqual(rtxctl.kiss_data(frames[0]), AX25_SPECIAL)

    def test_split_and_merged_frames(self):
        dec = rtxctl.KissDecoder()
        data = (rtxctl.kiss_frame(b"one") + rtxctl.kiss_frame(b"t\xc0o")
                + b"\xc0\xc0")  # Empty frames are nothing
        out = []
        for i in range(len(data)):  # One byte at a time, even mid escape
            out += dec.feed(data[i:i + 1])
        self.assertEqual(out, [b"\x00one", b"\x00t\xc0o"])

    def test_bad_escape_keeps_the_byte(self):
        dec = rtxctl.KissDecoder()
        self.assertEqual(dec.feed(b"\xc0\x00a\xdbb\xc0"), [b"\x00ab"])

    def test_long_frame_dropped(self):
        dec = rtxctl.KissDecoder()
        junk = b"\xc0\x00" + bytes(rtxctl.KISS_FRAME_MAX + 10)
        self.assertEqual(dec.feed(junk + b"\xc0" + rtxctl.kiss_frame(b"ok")),
                         [b"\x00ok"])

    def test_only_port0_data_frames(self):
        self.assertIsNone(rtxctl.kiss_data(b"\x01\x28"))   # TXDELAY
        self.assertIsNone(rtxctl.kiss_data(b"\x10abc"))     # Port 1 data
        self.assertIsNone(rtxctl.kiss_data(b"\xff"))        # Return
        self.assertIsNone(rtxctl.kiss_data(b"\x00"))        # Empty
        self.assertEqual(rtxctl.kiss_data(b"\x00abc"), b"abc")


class FakeHotspotRadio:
    """CMD_HOTSPOT as the radio answers it."""

    def __init__(self, mode: str = "ysf") -> None:
        self.mode = mode
        self.error = 0
        self.sent: list = []

    def command(self, cmd, payload=b"", timeout=0.5):
        assert cmd == rtxctl.CMD_HOTSPOT
        if payload[0] == rtxctl.HOTSPOT_STATUS:
            return struct.pack("<BBHIII", rtxctl.HOTSPOT_SENDING,
                               rtxctl.MODES[self.mode], 400, 0, 0, 0)
        if payload[0] == rtxctl.HOTSPOT_SEND:
            if self.error:
                raise rtxctl.LinkError("refused", self.error)
            self.sent.append(payload[1:])
        return b""


class Mmdvm(unittest.TestCase):
    """The frames as the MMDVM specification of 2015 has them."""

    def setUp(self):
        self.radio = FakeHotspotRadio()
        self.now = 100.0
        self.modem = rtxctl.MmdvmModem(self.radio, lambda: self.now)

    def ask(self, data: str) -> str:
        frames = self.modem.decoder.feed(bytes.fromhex(data))
        return b"".join(self.modem.answer(*f) for f in frames).hex()

    def test_decoder(self):
        decoder = rtxctl.MmdvmDecoder()
        self.assertEqual(decoder.feed(b"\x55\xe0"), [])
        self.assertEqual(decoder.feed(b"\x03\x00\xe0\x04\x03"),
                         [(0, b"")])
        self.assertEqual(decoder.feed(b"\x01\xe0\x00\xe0\x03\x01"),
                         [(3, b"\x01"), (1, b"")])

    def test_version(self):
        self.assertEqual(self.ask("e00300"),
                         "e00b0001" + b"OpenRTX".hex())

    def test_status(self):
        # System Fusion enabled, idle, TX on, room for 3 of its frames
        self.assertEqual(self.ask("e00301"), "e00a0104000100000003")
        self.radio.mode = "dstar"
        self.assertEqual(self.ask("e00301"), "e00a01010001" "1e000000")
        self.radio.mode = "fm"
        self.assertEqual(self.ask("e00301"), "e00a0100000100000000")

    def test_config_and_mode(self):
        self.assertEqual(self.ask("e0090200070a008080"), "e0047002")
        self.assertEqual(self.ask("e0090200030a008080"), "e0057f0204")
        self.assertEqual(self.ask("e00802000700 8080"), "e0057f0204")
        self.assertEqual(self.ask("e0040303"), "e0047003")
        self.assertEqual(self.ask("e00301")[8:10], "03")
        self.assertEqual(self.ask("e0040302"), "e0057f0302")
        self.assertEqual(self.ask("e0040300"), "e0047003")

    def test_to_the_air(self):
        frame = bytes(range(120))
        self.assertEqual(self.ask("e07b20" + frame.hex()), "")
        self.assertEqual(self.radio.sent, [b"\x20" + frame])
        self.radio.error = -rtxctl.EBUSY
        self.assertEqual(self.ask("e07b20" + frame.hex()), "e0057f2005")
        self.radio.error = -rtxctl.EPERM
        self.assertEqual(self.ask("e00313"), "e0057f1302")
        self.radio.error = -rtxctl.EINVAL
        self.assertEqual(self.ask("e00f11" + "00" * 12), "e0057f1104")

    def test_no_dmr(self):
        self.assertEqual(self.ask("e02518" + "00" * 34), "e0057f1801")

    def test_from_the_air(self):
        frame = b"\x20" + bytes(120)
        self.assertEqual(self.modem.received(frame), b"\xe0\x7b" + frame)
        self.assertEqual(self.modem.received(b"\x13"), b"\xe0\x03\x13")
        # Enough of this call, until its end or a pause
        self.assertEqual(self.ask("e00321"), "")
        self.assertEqual(self.modem.received(frame), b"")
        self.assertEqual(self.modem.received(b"\x22"), b"")
        self.assertNotEqual(self.modem.received(frame), b"")
        self.ask("e00321")
        self.now += 1
        self.assertNotEqual(self.modem.received(frame), b"")

    def test_pty(self):
        link = FakeLink(self.radio)
        modem = rtxctl.MmdvmModem(link)
        try:
            fd = os.open(modem.open_pty(), os.O_RDWR | os.O_NOCTTY)
            os.write(fd, bytes.fromhex("e00300"))
            modem.poll(1)
            self.assertTrue(os.read(fd, 100).endswith(b"OpenRTX"))
            os.close(fd)
        finally:
            modem.close()
            link.close()


class KissBridgeTest(unittest.TestCase):
    def setUp(self):
        self.radio = FakeKissRadio()
        self.link = FakeLink(self.radio)
        self.warnings: list = []
        self.bridge = rtxctl.KissBridge(self.link, self.warnings.append)
        self.link.command(rtxctl.CMD_KISS, bytes([rtxctl.KISS_START]))

    def tearDown(self):
        self.bridge.close()
        self.link.close()

    def test_tcp_both_ways(self):
        import socket
        port = self.bridge.open_tcp("127.0.0.1", 0)
        client = socket.create_connection(("127.0.0.1", port))
        client.settimeout(2)
        for _ in range(3):
            self.bridge.poll(0.05)
        self.assertEqual(len(self.bridge.clients), 1)

        # PC to radio: a data frame, then TXDELAY, which is ignored
        client.sendall(rtxctl.kiss_frame(AX25_SPECIAL)
                       + b"\xc0\x01\x28\xc0")
        for _ in range(3):
            self.bridge.poll(0.05)
        self.assertEqual(self.radio.sent, [AX25_SPECIAL])

        # Radio to PC
        self.link.events.put(rtxctl.Event(rtxctl.EVT_KISS, AX25_SPECIAL))
        self.bridge.poll(0.05)
        dec = rtxctl.KissDecoder()
        self.assertEqual(dec.feed(client.recv(4096)),
                         [b"\x00" + AX25_SPECIAL])

        # A closed client is forgotten
        client.close()
        for _ in range(3):
            self.bridge.poll(0.05)
        self.assertEqual(self.bridge.clients, [])

    def test_pty_both_ways(self):
        import os
        import tty
        path = self.bridge.open_pty()
        fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
        tty.setraw(fd)
        try:
            os.write(fd, rtxctl.kiss_frame(AX25))
            for _ in range(3):
                self.bridge.poll(0.05)
            self.assertEqual(self.radio.sent, [AX25])

            self.link.events.put(rtxctl.Event(rtxctl.EVT_KISS, AX25))
            self.bridge.poll(0.05)
            dec = rtxctl.KissDecoder()
            self.assertEqual(dec.feed(os.read(fd, 4096)),
                             [b"\x00" + AX25])
        finally:
            os.close(fd)

    def test_pty_link(self):
        import os
        with tempfile.TemporaryDirectory() as tmp:
            target = os.path.join(tmp, "kiss")
            self.assertEqual(self.bridge.open_pty(target), target)
            self.assertTrue(os.path.islink(target))
            self.bridge.close()
            self.assertFalse(os.path.lexists(target))

    def test_refused_frame_warns_once_a_second(self):
        self.radio.tx_allowed = False
        client = rtxctl.KissClient(-1)
        data = rtxctl.kiss_frame(AX25)
        self.bridge.from_client(client, data + data)
        self.assertEqual(len(self.warnings), 1)
        self.assertIn("kiss_tx", self.warnings[0])
        self.assertEqual(self.bridge.sent, 0)

    def test_other_events_ignored(self):
        self.link.events.put(rtxctl.Event(rtxctl.EVT_MESSAGE, b"x"))
        self.bridge.deliver_events()
        self.assertEqual(self.bridge.received, 0)

    def test_parse_tcp(self):
        self.assertEqual(rtxctl.parse_tcp("8001"), ("127.0.0.1", 8001))
        self.assertEqual(rtxctl.parse_tcp("0.0.0.0:9000"),
                         ("0.0.0.0", 9000))



class ConfigSet(unittest.TestCase):
    TEXT = '[pocsag]\npocsag_text = "test" ; text\n'

    def test_quotes_a_value_with_spaces(self):
        out = rtxctl.config_set_line(self.TEXT, "pocsag_text", "A B")
        self.assertIn('pocsag_text = "A B" ; text', out)

    def test_keeps_a_quoted_value(self):
        out = rtxctl.config_set_line(self.TEXT, "pocsag_text", '"A B"')
        self.assertIn('pocsag_text = "A B" ; text', out)

    def test_refuses_a_key_of_another_section(self):
        with self.assertRaisesRegex(rtxctl.LinkError, "section pocsag"):
            rtxctl.config_set_line(self.TEXT, "m17.pocsag_text", "A")

    def test_sets_directly_or_leaves_it_to_the_file(self):
        class Link:
            status = 0
            sent: list = []

            def command(self, cmd, payload):
                self.sent.append(payload)
                if self.status:
                    raise rtxctl.LinkError("no", self.status)
                return b""

        link = Link()
        self.assertTrue(rtxctl.config_set_direct(link, "ui.a", '"x \\"y"'))
        self.assertEqual(link.sent, [b'\x04ui.a\0x "y'])
        for link.status in (-rtxctl.ENOENT, -rtxctl.ENOTSUP):
            self.assertFalse(rtxctl.config_set_direct(link, "a", "1"))
        link.status = -rtxctl.EINVAL
        with self.assertRaisesRegex(rtxctl.LinkError, "a=1"):
            rtxctl.config_set_direct(link, "a", "1")

    def test_waits_while_the_radio_transmits(self):
        class Link:
            busy = 2

            def command(self, cmd, payload, timeout=0.5):
                if self.busy:
                    self.busy -= 1
                    raise rtxctl.LinkError("busy", -rtxctl.EBUSY)
                return struct.pack("<HHH", 3, 0, 0)

        link = Link()
        with unittest.mock.patch.object(rtxctl, "CONFIG_TX_POLL_S", 0), \
                contextlib.redirect_stderr(io.StringIO()) as err:
            self.assertEqual(rtxctl.config_reload(link), (3, 0, 0))
        self.assertEqual(err.getvalue().count("waiting"), 1)
        link.busy = 1000000
        with unittest.mock.patch.object(rtxctl, "CONFIG_TX_POLL_S", 0), \
                unittest.mock.patch.object(rtxctl, "CONFIG_TX_WAIT_S", 0.01), \
                contextlib.redirect_stderr(io.StringIO()), \
                self.assertRaisesRegex(rtxctl.LinkError, "still busy"):
            rtxctl.config_reload(link)

    def test_adds_a_new_key_to_its_section(self):
        out = rtxctl.config_set_line(self.TEXT, "pocsag.new_key", "1")
        self.assertIn("new_key = 1", out)

    def test_missing_port_is_one_line(self):
        with self.assertRaisesRegex(rtxctl.LinkError, "no radio at"):
            rtxctl.open_port("/dev/no-such-port")


class FakeScriptRadio:
    """The script commands, and a volume with only their files."""

    def __init__(self) -> None:
        self.files: dict = {}
        self.running: set = set()
        self.autostart: set = set()
        self.output = b""
        self.sent: list = []

    def command(self, cmd, payload=b"", timeout=0.5, once=False):
        self.sent.append((cmd, payload))
        if cmd == rtxctl.CMD_FS_MKDIR:
            return b""
        if cmd == rtxctl.CMD_FS_WRITE:
            offset, size = struct.unpack("<IB", payload[:5])
            path = payload[5:5 + size].decode()
            old = self.files.get(path, b"") if offset else b""
            self.files[path] = old + payload[5 + size:]
            return b""
        if cmd == rtxctl.CMD_FS_RENAME:
            old, new = payload.decode().split("\0")
            self.files[new] = self.files.pop(old)
            return b""
        if cmd == rtxctl.CMD_CHANNEL:
            return b""
        if cmd == rtxctl.CMD_SAVE_CHANNEL:
            return b"\x04\x00\x00"
        assert cmd == rtxctl.CMD_SCRIPT
        return self.script(payload[0], payload[1:], once)

    def script(self, op, data, once):
        assert once
        if op == rtxctl.SCRIPT_LIST:
            names = sorted(path[9:-4] for path in self.files)
            index = struct.unpack("<H", data)[0]
            if index >= len(names):
                raise rtxctl.LinkError("none", -rtxctl.ENOENT)
            name = names[index]
            return (bytes([name in self.running, name in self.autostart])
                    + name.encode())
        if op in (rtxctl.SCRIPT_START, rtxctl.SCRIPT_CHECK):
            if b"BAD" in self.files[f"/scripts/{data.decode()}.rtx"]:
                raise rtxctl.LinkError("EINVAL", -22,
                                       b"\x03\x00unknown command")
            if op == rtxctl.SCRIPT_START:
                self.output += b"hello: hi\n"
        if op == rtxctl.SCRIPT_OUTPUT:
            position = struct.unpack("<I", data)[0]
            return (struct.pack("<I", len(self.output))
                    + self.output[position:])
        if op == rtxctl.SCRIPT_STATUS:
            return bytes([len(self.running), 0, 1, 0])
        return b""


class ScriptsOnTheRadio(unittest.TestCase):
    def run_cli(self, radio, *argv):
        args = rtxctl.build_parser().parse_args(argv)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            args.func(radio, args)
        return out.getvalue()

    def file(self, name, text):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        path = Path(folder.name) / name
        path.write_text(text)
        return str(path)

    def test_put_and_run(self):
        radio = FakeScriptRadio()
        radio.output = b"old: before\n"
        path = self.file("hello.rtx", "ECHO hi\n")
        self.assertEqual(self.run_cli(radio, "script", "run", path),
                         "hello: hi\n")
        self.assertEqual(radio.files, {"/scripts/hello.rtx": b"ECHO hi\n"})
        self.run_cli(radio, "script", "put", path, "other")
        self.assertIn("/scripts/other.rtx", radio.files)

    def test_an_error_names_its_line(self):
        radio = FakeScriptRadio()
        with self.assertRaisesRegex(rtxctl.LinkError,
                                    "line 3: unknown command"):
            self.run_cli(radio, "script", "put", self.file("x.rtx", "BAD"))

    def test_list(self):
        radio = FakeScriptRadio()
        radio.files = {"/scripts/a.rtx": b"", "/scripts/b.rtx": b""}
        radio.running, radio.autostart = {"b"}, {"a"}
        text = self.run_cli(radio, "script", "ls").splitlines()
        self.assertRegex(text[0], "^a +stopped +at power-on$")
        self.assertRegex(text[1], "^b +running$")
        self.assertIn("may transmit: no", text[2])
        self.assertIn("crashed", text[3])

    def test_names(self):
        self.assertEqual(rtxctl.script_name("/tmp/a.b.rtx"), "a.b")
        for name in ("", ".rtx", ".hidden", "x" * 24):
            with self.assertRaises(rtxctl.LinkError):
                rtxctl.script_name(name)

    def test_bytes_sent(self):
        radio = FakeScriptRadio()
        self.run_cli(radio, "script", "autostart", "a", "on")
        self.run_cli(radio, "script", "stop")
        self.run_cli(radio, "channel", "300")
        self.assertEqual(radio.sent, [(rtxctl.CMD_SCRIPT, b"\x05\x01a"),
                                      (rtxctl.CMD_SCRIPT, b"\x04"),
                                      (rtxctl.CMD_CHANNEL, b"\x2b\x01")])
        with self.assertRaises(rtxctl.LinkError):
            self.run_cli(radio, "channel", "0")


class TestSaveChannel(unittest.TestCase):
    def test_bytes_sent(self):
        radio = FakeScriptRadio()
        run = ScriptsOnTheRadio.run_cli
        run(self, radio, "save-channel")
        run(self, radio, "save-channel", "My repeater")
        self.assertEqual(radio.sent,
                         [(rtxctl.CMD_SAVE_CHANNEL, b"\0"),
                          (rtxctl.CMD_SAVE_CHANNEL, b"\0My repeater")])
        with self.assertRaises(rtxctl.LinkError):  # The zone was full
            run(self, radio, "save-channel", "x", "--zone")
        with self.assertRaises(rtxctl.LinkError):
            run(self, radio, "save-channel", "x" * 17)


class TestSonde(unittest.TestCase):
    PAYLOAD = struct.pack(rtxctl.SONDE_FORMAT, 1500, b"P2740387", 7683, 0x0D,
                          13, 26, 50950408, -9445825, 9009, -664, 2681, 289,
                          12345, 270)

    def run_cli(self, payloads):
        class Radio:
            def command(self, cmd, payload=b"", timeout=0.5, once=False):
                assert cmd == rtxctl.CMD_SONDE
                if payloads is None:
                    raise rtxctl.LinkError("mode", -rtxctl.EPERM)
                if payload[0] >= len(payloads):
                    raise rtxctl.LinkError("none", -rtxctl.ENOENT)
                return payloads[payload[0]]

        args = rtxctl.build_parser().parse_args(["sonde"])
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            args.func(Radio(), args)
        return out.getvalue()

    def test_list(self):
        self.assertEqual(len(self.PAYLOAD), 41)
        encrypted = struct.pack(rtxctl.SONDE_FORMAT, 0, b"N5140102", 6359, 6,
                                0, 26, 0, 0, 0, 0, 0, 0, 0xFFFFFFFF, 0xFFFF)
        dfm = struct.pack(rtxctl.SONDE_FORMAT, 0, b"DFM", 1, 0x10,
                          0, 0, 0, 0, 0, 0, 0, 0, 0xFFFFFFFF, 0xFFFF)
        text = self.run_cli([self.PAYLOAD, encrypted, dfm]).splitlines()
        self.assertEqual(text[0], "RS41 P2740387, frame 7683, 50.95041 -9.44582, "
                         "9009 m, -6.6 m/s, 97 km/h to 289 deg, 13 satellites,"
                         " 12.3 km away at 270 deg, falling, battery 2.6 V, "
                         "2 s ago")
        self.assertEqual(text[1], "RS41 N5140102, frame 6359, encrypted, "
                         "battery 2.6 V, 0 s ago")
        self.assertEqual(text[2], "DFM DFM, frame 1, no position, 0 s ago")
        self.assertEqual(self.run_cli([]), "no sonde heard\n")

    def test_wrong_mode(self):
        with self.assertRaisesRegex(rtxctl.LinkError, "mode sonde"):
            self.run_cli(None)


class TestOok(unittest.TestCase):
    """A radio that hears two devices and 1000 samples a read."""

    def setUp(self):
        self.calls = []
        self.samples = list(range(-500, 500))
        self.clock = 0.0

    def command(self, cmd, payload=b"", timeout=0.5, once=False):
        assert cmd == rtxctl.CMD_OOK_RX
        op = payload[0]
        self.calls.append(op)
        if op == rtxctl.OOK_STATUS:
            return struct.pack(rtxctl.OOK_STATUS_FORMAT, 5000, -120, 1, 0, 2,
                               7, 40, 0)
        if op == rtxctl.OOK_HEARD:
            if payload[1] > 1:
                raise rtxctl.LinkError("none", -rtxctl.ENOENT)
            text = (b"Unknown 28", b"EV1527 9A345 3")[payload[1]]
            return struct.pack(rtxctl.OOK_HEARD_FORMAT, 2000, 4, payload[1], 0,
                               0x9A345, 0, 350, 0, 255, 1, 3, 0) + text
        if op == rtxctl.OOK_UNKNOWN:
            first = struct.unpack("<H", payload[1:])[0]
            return struct.pack("<3h", 750, -250, 1000)[2 * first:]
        if op in (rtxctl.OOK_SAMPLES, rtxctl.OOK_TIMES):
            self.clock += 0.1
            position = struct.unpack("<I", payload[1:])[0]
            start = 0 if op == rtxctl.OOK_TIMES else position
            start = max(start, position)
            if start == 252:  # Read too late
                start = 352
            part = self.samples[start:start + 252]
            return struct.pack(f"<I{len(part)}h", start, *part)
        return b""

    def run_cli(self, *argv):
        args = rtxctl.build_parser().parse_args(["ook", *argv])
        out = io.StringIO()
        with contextlib.redirect_stdout(out), \
                unittest.mock.patch("time.monotonic", lambda: self.clock), \
                unittest.mock.patch("time.sleep", lambda s: None):
            args.func(self, args)
        return out.getvalue()

    def test_list(self):
        self.assertEqual(self.run_cli("list").splitlines(), [
            "Unknown 28, 4 times, 2 s ago", "  times, us: 750 -250 1000",
            "EV1527 9A345 3, 4 times, 2 s ago"])
        self.assertEqual(self.run_cli("status"), "noise 5000, carrier on at "
                         "-120, 2 devices, 40 times read\n")

    def test_capture(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "a.wav")
            self.run_cli("capture", path, "--seconds", "1")
            with wave.open(path) as wav:
                self.assertEqual(wav.getframerate(), 24000)
                data = wav.readframes(wav.getnframes())
        samples = list(struct.unpack(f"<{len(data) // 2}h", data))
        self.assertEqual(samples, self.samples[:252] + [0] * 100
                         + self.samples[352:])
        self.assertEqual(self.calls[0], rtxctl.OOK_START)
        self.assertEqual(self.calls[-1], rtxctl.OOK_STOP)

    def test_times(self):
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "a.txt")
            self.run_cli("times", path, "--seconds", "0.35")
            with open(path, encoding="ascii") as lines:
                times = [int(x) for x in lines if not x.startswith("#")]
        self.assertEqual(times, self.samples[40:])

    def test_wrong_mode(self):
        def refuse(*_args, **_kwargs):
            raise rtxctl.LinkError("mode", -rtxctl.EPERM)
        self.command = refuse
        with self.assertRaisesRegex(rtxctl.LinkError, "mode ook"):
            self.run_cli("list")


class RadioNameTest(unittest.TestCase):
    def test_ping_of_old_and_new_firmware(self):
        for size in (10, 16):
            data = b"\x01\xfc\x01" + b"MD-UV380".ljust(size, b"\0")
            version, longest, name = rtxctl.parse_ping(data)
            self.assertEqual((version, longest), (1, 508))
            self.assertEqual(name.rstrip(b"\0"), b"MD-UV380")

    def test_port_by_name(self):
        with tempfile.TemporaryDirectory() as folder:
            emulator = Path(folder) / "emulator"
            ports = Path(folder) / "by-id"
            ports.mkdir()
            with unittest.mock.patch.object(
                    rtxctl, "DEFAULT_PORTS", (str(emulator), "/dev/ttyACM0")):
                (ports / "usb-Espressif_USB_JTAG-if00").touch()
                self.assertEqual(rtxctl.default_port(str(ports)),
                                 "/dev/ttyACM0")
                radio = ports / "usb-OpenRTX_MD-UV390_Plus_1-if00"
                radio.touch()
                self.assertEqual(rtxctl.default_port(str(ports)), str(radio))
                emulator.touch()
                self.assertEqual(rtxctl.default_port(str(ports)),
                                 str(emulator))

    def test_backup_under_the_old_name(self):
        self.assertTrue(rtxctl.same_radio("MD-UV380", "MD-UV390 Plus"))
        self.assertTrue(rtxctl.same_radio("MD-UV390 Plus", "MD-UV390 Plus"))
        self.assertFalse(rtxctl.same_radio("GD-77", "MD-UV390 Plus"))
        self.assertFalse(rtxctl.same_radio(None, "MD-UV390 Plus"))


if __name__ == "__main__":
    if "--tun-ping-child" in sys.argv:
        tun_ping_child()
    unittest.main()
