#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Serve the companion app (scripts/companion/) and bridge it to the radio.

The browser opens a WebSocket on /ws; its binary messages are the bytes of
the host link's serial stream, in both directions. See
docs/specs/companion-app.md. Python standard library only.
"""

from __future__ import annotations

import base64
import hashlib
import json
import shutil
import socket
import struct
import subprocess
import sys
import threading
import webbrowser
from functools import partial
from http import HTTPStatus
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse

WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
APP_DIR = Path(__file__).resolve().parent / "companion"
OP_CONT, OP_TEXT, OP_BIN, OP_CLOSE, OP_PING, OP_PONG = 0, 1, 2, 8, 9, 10
FRAME_MAX = 1 << 20


def ws_accept(key: str) -> str:
    return base64.b64encode(
        hashlib.sha1((key + WS_GUID).encode()).digest()).decode()


def ws_encode(opcode: int, payload: bytes) -> bytes:
    """A server frame: final, unmasked."""
    head = bytes([0x80 | opcode])
    n = len(payload)
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + struct.pack(">H", n)
    else:
        head += bytes([127]) + struct.pack(">Q", n)
    return head + payload


def read_exact(stream, n: int) -> bytes:
    data = b""
    while len(data) < n:
        chunk = stream.read(n - len(data))
        if not chunk:
            raise EOFError
        data += chunk
    return data


def ws_read(stream) -> tuple[int, bytes]:
    """The next message of a client: (opcode, payload), fragments joined."""
    message, first = b"", None
    while True:
        b0, b1 = read_exact(stream, 2)
        opcode = b0 & 0x0F
        n = b1 & 0x7F
        if n == 126:
            n = struct.unpack(">H", read_exact(stream, 2))[0]
        elif n == 127:
            n = struct.unpack(">Q", read_exact(stream, 8))[0]
        if n > FRAME_MAX:
            raise EOFError
        mask = read_exact(stream, 4) if b1 & 0x80 else None
        data = read_exact(stream, n)
        if mask:
            data = bytes(b ^ mask[i % 4] for i, b in enumerate(data))
        if opcode >= OP_CLOSE:
            return opcode, data
        if first is None:
            first = opcode
        message += data
        if b0 & 0x80:
            return first, message


class Bridge(ThreadingHTTPServer):
    """The HTTP server; holds the port opened for the one WebSocket client."""

    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, port_path: str, open_port) -> None:
        self.port_path = port_path
        self.open_port = open_port
        self.client_lock = threading.Lock()
        super().__init__(address, partial(Handler, directory=str(APP_DIR)))


class Handler(SimpleHTTPRequestHandler):
    server: Bridge

    def log_message(self, fmt, *args) -> None:
        pass

    def end_headers(self) -> None:
        self.send_header("Cache-Control", "no-store")
        super().end_headers()

    def origin_ok(self) -> bool:
        origin = self.headers.get("Origin")
        if not origin:
            return True
        host = self.headers.get("Host", "")
        return urlparse(origin).netloc == host

    def do_GET(self) -> None:
        path = urlparse(self.path).path
        if path == "/api/info":
            body = json.dumps({"port": self.server.port_path}).encode()
            self.send_response(HTTPStatus.OK)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        elif path == "/ws":
            self.websocket()
        else:
            super().do_GET()

    def websocket(self) -> None:
        key = self.headers.get("Sec-WebSocket-Key")
        if (self.headers.get("Upgrade", "").lower() != "websocket") or \
                not key or not self.origin_ok():
            self.send_error(HTTPStatus.BAD_REQUEST)
            return
        if not self.server.client_lock.acquire(blocking=False):
            self.send_error(HTTPStatus.CONFLICT, "another client is connected")
            return
        try:
            try:
                port = self.server.open_port(self.server.port_path)
            except (OSError, RuntimeError) as err:  # Also LinkError
                self.send_error(HTTPStatus.SERVICE_UNAVAILABLE,
                                f"cannot open the port: {err}")
                return
            self.send_response(HTTPStatus.SWITCHING_PROTOCOLS)
            self.send_header("Upgrade", "websocket")
            self.send_header("Connection", "Upgrade")
            self.send_header("Sec-WebSocket-Accept", ws_accept(key))
            self.end_headers()
            self.wfile.flush()
            self.pump(port)
        finally:
            self.server.client_lock.release()

    def pump(self, port) -> None:
        send_lock = threading.Lock()
        running = threading.Event()
        running.set()

        def send(opcode: int, data: bytes) -> None:
            with send_lock:
                self.wfile.write(ws_encode(opcode, data))
                self.wfile.flush()

        def from_port() -> None:
            try:
                while running.is_set():
                    data = port.read()
                    if data:
                        send(OP_BIN, data)
            except OSError:
                pass
            if running.is_set():
                running.clear()
                try:
                    send(OP_CLOSE, b"")
                    self.connection.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass

        reader = threading.Thread(target=from_port, daemon=True)
        reader.start()
        try:
            while running.is_set():
                opcode, data = ws_read(self.rfile)
                if opcode == OP_BIN:
                    port.write(data)
                elif opcode == OP_PING:
                    send(OP_PONG, data)
                elif opcode == OP_CLOSE:
                    break
        except (EOFError, OSError):
            pass
        finally:
            running.clear()
            safe_state(port)
            reader.join(timeout=1)
            port.close()


def safe_state(port) -> None:
    """Leave the radio as rtxctl does: PTT released, events off, whatever the
    page did before it went away."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import rtxctl
    try:
        for seq, (cmd, payload) in enumerate(
                ((rtxctl.CMD_PTT, b"\x00"), (rtxctl.CMD_SET_EVENTS, b"\x00")),
                start=250):
            port.write(rtxctl.slip_encode(rtxctl.build_frame(cmd, seq,
                                                             payload)))
    except OSError:
        pass


def serve(args) -> int:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import rtxctl
    path = args.port or rtxctl.default_port()
    server = Bridge((args.host, args.http_port), path, rtxctl.Port)
    url = f"http://{args.host}:{server.server_address[1]}/"
    print(f"companion app on {url}, radio on {path}", flush=True)
    webview = None
    if args.app:
        try:
            import webview  # type: ignore  # optional native window
        except ImportError:
            webview = None
    try:
        if webview is not None:
            threading.Thread(target=server.serve_forever, daemon=True).start()
            webview.create_window("OpenRTX", url)
            webview.start()
        else:
            if args.app:
                open_app_window(url)
            elif args.open:
                webbrowser.open(url)
            server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


def open_app_window(url: str) -> None:
    """The --app mode of a Chromium based browser, else the default
    browser."""
    for name in ("chromium", "chromium-browser", "google-chrome",
                 "google-chrome-stable", "microsoft-edge", "brave-browser"):
        exe = shutil.which(name)
        if exe:
            subprocess.Popen([exe, f"--app={url}"])
            return
    webbrowser.open(url)
