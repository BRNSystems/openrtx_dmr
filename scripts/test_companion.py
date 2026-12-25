#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of the companion app's bridge (rtxctl_serve.py) that need no radio.
Run: python3 scripts/test_companion.py

The "radio" is a fake port that answers PING and records what it is sent.
"""

import base64
import http.client
import io
import os
import queue
import socket
import struct
import sys
import threading
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtxctl  # noqa: E402
import rtxctl_serve as serve  # noqa: E402


class FakePort:
    """Answers PING, records writes; read() yields queued bytes."""

    instances: list = []

    def __init__(self, path):
        self.path = path
        self.written = bytearray()
        self.incoming: queue.Queue = queue.Queue()
        self.closed = False
        self.decoder = rtxctl.SlipDecoder()
        FakePort.instances.append(self)

    def read(self):
        try:
            return self.incoming.get(timeout=0.05)
        except queue.Empty:
            return b""

    def write(self, data):
        self.written += data
        for frame in self.decoder.feed(data):
            parsed = rtxctl.parse_frame(frame)
            if parsed and parsed[0] == rtxctl.CMD_PING:
                payload = bytes([0]) + struct.pack("<BH10s", 1, 512, b"Fake")
                self.incoming.put(rtxctl.slip_encode(rtxctl.build_frame(
                    rtxctl.CMD_PING | rtxctl.RESPONSE, parsed[1], payload)))

    def close(self):
        self.closed = True


def client_frame(opcode: int, payload: bytes) -> bytes:
    mask = b"\x01\x02\x03\x04"
    head = bytes([0x80 | opcode])
    n = len(payload)
    if n < 126:
        head += bytes([0x80 | n])
    else:
        head += bytes([0x80 | 126]) + struct.pack(">H", n)
    return head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload))


class WsClient:
    def __init__(self, port: int, origin=None):
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=3)
        key = base64.b64encode(os.urandom(16)).decode()
        lines = ["GET /ws HTTP/1.1", f"Host: 127.0.0.1:{port}",
                 "Upgrade: websocket", "Connection: Upgrade",
                 f"Sec-WebSocket-Key: {key}", "Sec-WebSocket-Version: 13"]
        if origin:
            lines.append(f"Origin: {origin}")
        self.sock.sendall(("\r\n".join(lines) + "\r\n\r\n").encode())
        self.file = self.sock.makefile("rb")
        self.status = self.file.readline().decode()
        self.headers = {}
        while True:
            line = self.file.readline().decode().strip()
            if not line:
                break
            name, _, value = line.partition(":")
            self.headers[name.lower()] = value.strip()
        self.key = key

    def send(self, data: bytes):
        self.sock.sendall(client_frame(serve.OP_BIN, data))

    def recv(self):
        return serve.ws_read(self.file)

    def close(self):
        self.file.close()
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.sock.close()


class Frames(unittest.TestCase):
    def test_accept_key_rfc6455(self):
        self.assertEqual(serve.ws_accept("dGhlIHNhbXBsZSBub25jZQ=="),
                         "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=")

    def test_encode_lengths(self):
        self.assertEqual(serve.ws_encode(2, b"ab"), b"\x82\x02ab")
        big = serve.ws_encode(2, bytes(300))
        self.assertEqual(big[:4], b"\x82\x7e\x01\x2c")
        self.assertEqual(len(serve.ws_encode(2, bytes(70000))), 70000 + 10)

    def test_read_masked_and_fragmented(self):
        wire = (bytes([0x02, 0x80 | 2]) + b"\0\0\0\0" + b"ab" +
                bytes([0x80, 0x80 | 2]) + b"\x01\x01\x01\x01" + bytes([ord("c") ^ 1, ord("d") ^ 1]))
        self.assertEqual(serve.ws_read(io.BytesIO(wire)), (2, b"abcd"))

    def test_read_extended_length(self):
        data = bytes(range(256)) * 2
        self.assertEqual(serve.ws_read(io.BytesIO(client_frame(2, data))),
                         (2, data))


class Bridge(unittest.TestCase):
    def setUp(self):
        FakePort.instances.clear()
        self.server = serve.Bridge(("127.0.0.1", 0), "/fake", FakePort)
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()

    def get(self, path):
        conn = http.client.HTTPConnection("127.0.0.1", self.port)
        conn.request("GET", path)
        return conn.getresponse()

    def test_serves_the_app(self):
        r = self.get("/")
        self.assertEqual(r.status, 200)
        self.assertIn(b"OpenRTX", r.read())
        self.assertEqual(self.get("/js/hostlink.js").status, 200)

    def test_info(self):
        self.assertEqual(self.get("/api/info").read(), b'{"port": "/fake"}')

    def test_bytes_pass_both_ways(self):
        ws = WsClient(self.port)
        self.assertIn("101", ws.status)
        self.assertEqual(ws.headers["sec-websocket-accept"],
                         serve.ws_accept(ws.key))
        ws.send(rtxctl.slip_encode(rtxctl.build_frame(rtxctl.CMD_PING, 5, b"")))
        opcode, data = ws.recv()
        frames = rtxctl.SlipDecoder().feed(data)
        self.assertEqual(rtxctl.parse_frame(frames[0])[:2],
                         (rtxctl.CMD_PING | rtxctl.RESPONSE, 5))
        ws.close()

    def test_second_client_refused(self):
        first = WsClient(self.port)
        second = WsClient(self.port)
        self.assertIn("409", second.status)
        first.close()
        second.close()

    def test_foreign_origin_refused(self):
        ws = WsClient(self.port, origin="http://evil.example")
        self.assertIn("400", ws.status)
        ws.close()

    def test_radio_left_safe_on_disconnect(self):
        ws = WsClient(self.port)
        ws.send(rtxctl.slip_encode(rtxctl.build_frame(rtxctl.CMD_PTT, 9, b"\x01")))
        ws.close()
        port = FakePort.instances[0]
        for _ in range(100):
            if port.closed:
                break
            threading.Event().wait(0.05)
        self.assertTrue(port.closed)
        frames = [rtxctl.parse_frame(f) for f in
                  rtxctl.SlipDecoder().feed(bytes(port.written))]
        sent = [(f[0], bytes(f[2])) for f in frames]
        self.assertIn((rtxctl.CMD_PTT, b"\x00"), sent)
        self.assertIn((rtxctl.CMD_SET_EVENTS, b"\x00"), sent)
        self.assertLess(sent.index((rtxctl.CMD_PTT, b"\x01")),
                        sent.index((rtxctl.CMD_PTT, b"\x00")))

    def test_port_that_cannot_open(self):
        def fail(path):
            raise OSError("no such device")
        self.server.open_port = fail
        ws = WsClient(self.port)
        self.assertIn("503", ws.status)
        ws.close()


if __name__ == "__main__":
    unittest.main()
