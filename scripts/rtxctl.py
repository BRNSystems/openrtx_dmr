#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Control an OpenRTX radio over its USB host link, and move data over DMR.

The protocol is described in openrtx/include/core/hostlink.h. Examples:

    rtxctl.py status
    rtxctl.py freq 433.450
    rtxctl.py mode dmr
    rtxctl.py sms 2308094 "hello"
    rtxctl.py m17 OM1ABC "hello"
    rtxctl.py hell "CQ DE OM1ABC"
    rtxctl.py dtmf "*12345#"
    rtxctl.py monitor
    rtxctl.py spy
    rtxctl.py file-send 2308094 photo.jpg
    rtxctl.py file-recv
    sudo rtxctl.py tun
    rtxctl.py emulate
    rtxctl.py audio-rx | aplay -f S16_LE -r 8000 -c 1
    arecord -f S16_LE -r 8000 -c 1 | rtxctl.py audio-tx
    rtxctl.py memory
    rtxctl.py dfu
    rtxctl.py crash
    rtxctl.py nvm
    rtxctl.py backup backups/2026-12-23
    rtxctl.py restore backups/2026-12-23 "External flash" --yes
    rtxctl.py ls /log
    rtxctl.py get /log/current.txt
    rtxctl.py put notes.txt /notes.txt
    rtxctl.py log
    rtxctl.py backup backups/2026-12-24 --verify
    rtxctl.py migrate --backup backups/2026-12-24 --yes
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import queue
import select
import struct
import sys
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

# -- Protocol constants, from openrtx/include/core/hostlink.h ---------------

VERSION = 1
RESPONSE = 0x80

CMD_PING = 0x01
CMD_STATUS = 0x02
CMD_SET_FREQ = 0x03
CMD_SET_MODE = 0x04
CMD_SET_DMR = 0x05
CMD_SET_POWER = 0x06
CMD_SET_EVENTS = 0x07
CMD_MEMORY = 0x08
CMD_BOOTLOADER = 0x09
CMD_CRASH_REPORT = 0x0A
CMD_SEND_SMS = 0x10
CMD_SEND_DMR_DATA = 0x11
CMD_SEND_DMR_BURSTS = 0x12
CMD_KEY = 0x20
CMD_SCREEN = 0x21
CMD_PTT = 0x22
CMD_AUDIO = 0x23
CMD_NVM_INFO = 0x30
CMD_NVM_READ = 0x31
CMD_NVM_ERASE = 0x32
CMD_NVM_WRITE = 0x33
CMD_FS_INFO = 0x50
CMD_FS_LIST = 0x51
CMD_FS_STAT = 0x52
CMD_FS_READ = 0x53
CMD_FS_WRITE = 0x54
CMD_FS_REMOVE = 0x55
CMD_FS_MKDIR = 0x56
CMD_FS_RENAME = 0x57
CMD_FS_FORMAT = 0x58
CMD_CPS_READ = 0x59
CMD_FS_UNMOUNT = 0x5A

EVT_MESSAGE = 0x40
EVT_DMR_DATA = 0x41
EVT_DMR_TX_DONE = 0x42
EVT_SPY = 0x43
EVT_SCREEN = 0x44
EVT_AUDIO = 0x45

EVENTS_MESSAGES = 0x01
EVENTS_DMR_DATA = 0x02
EVENTS_SPY = 0x04
EVENTS_SCREEN = 0x08
EVENTS_AUDIO = 0x10

SCREEN_RGB565_RLE = 0
SCREEN_BW = 1

AUDIO_SAMPLES = 160
AUDIO_BYTES = 2 * AUDIO_SAMPLES
PTT_KEEPALIVE_S = 1.0
DMR_DATA_MTU = 500
DMR_BLOCK_BYTES = 12
MAX_BURSTS = 42
NVM_READ_MAX = 512
NVM_WRITE_MAX = 256
NVM_WRITE = 0x01
NVM_ERASE = 0x02
FS_READ_MAX = 512
FS_WRITE_MAX = 256
FS_PATH_MAX = 127
FS_FORMAT_WORD = b"FORMAT"
FS_TYPE_FILE = 1
FS_TYPE_DIR = 2
LOG_CURRENT = "/log/current.txt"   # openrtx/include/core/log.h
LOG_PREVIOUS = "/log/previous.txt"
CPS_READ_MAX = 512        # openrtx/include/core/hostlink.h
CPS_ZONE_MAX = 64
CPS_RXGROUP_MAX = 32
CPS_DIR = "/cps"          # platform/drivers/CPS/cps_io_fs.h
CPS_CODEPLUG = "/cps/codeplug.rtxc"
CPS_RXGROUPS = "/cps/rxgroups.bin"

SAP_IP = 0x04
SAP_PROPRIETARY = 0x09
TRANSPORT_DMR = 4
TRANSPORT_CW = 5
TRANSPORT_HELL = 6
TRANSPORT_DTMF = 7
TRANSPORT_M17 = 8

# DMR message formats, as transports: enum sms_transport
DMR_FORMATS = {"tms": TRANSPORT_DMR, "standard": 9, "etsi": 10, "hytera": 11,
               "defined": 12}
DTMF_DIGITS = set("0123456789*#ABCDabcd")
DATA_HEADER = 6

# enum opmode, openrtx/include/rtx/rtx.h
MODES = {
    "fm": 1, "dmr": 2, "m17": 3, "rtty": 4, "pocsag": 5, "ook": 6,
    "aprs": 7, "cw": 8, "sstv": 9, "dmr2": 10, "ysf": 11,
}
MODE_NAMES = {v: k.upper() for k, v in MODES.items()}
MODE_NAMES[0] = "NONE"

TRANSPORTS = {1: "RTTY", 2: "POCSAG", 3: "APRS", 4: "DMR", 5: "CW", 6: "HELL",
              7: "DTMF", 8: "M17", 9: "DMR Standard", 10: "DMR ETSI",
              11: "DMR Hytera", 12: "DMR Defined"}

# enum key, openrtx/include/interfaces/keyboard.h
KEYS = {str(d): 1 << d for d in range(10)}
KEYS.update({
    "star": 1 << 10, "*": 1 << 10, "hash": 1 << 11, "#": 1 << 11,
    "enter": 1 << 12, "esc": 1 << 13, "up": 1 << 14, "down": 1 << 15,
    "left": 1 << 16, "right": 1 << 17, "moni": 1 << 18, "f1": 1 << 19,
    "f2": 1 << 20, "f3": 1 << 21, "f4": 1 << 22, "f5": 1 << 23,
    "f6": 1 << 24, "volup": 1 << 25, "voldown": 1 << 26,
})

DEFAULT_PORTS = ("/tmp/openrtx_hostlink", "/dev/ttyACM0")

# enum hostlinkStatus: Linux errno numbers, whatever the PC runs
STATUS_NAMES = {
    1: "not in the right mode (EPERM)",
    2: "no such file or NVM area (ENOENT)",
    5: "error (EIO)",
    9: "file not open for that (EBADF)",
    11: "try again (EAGAIN)",
    12: "out of memory (ENOMEM)",
    16: "busy (EBUSY)",
    17: "file exists (EEXIST)",
    19: "no file system on the radio: rtxctl.py fs-format (ENODEV)",
    20: "not a directory (ENOTDIR)",
    21: "is a directory (EISDIR)",
    22: "invalid argument (EINVAL)",
    27: "file too large (EFBIG)",
    28: "file system full (ENOSPC)",
    34: "out of range (ERANGE)",
    36: "name too long (ENAMETOOLONG)",
    39: "directory not empty (ENOTEMPTY)",
    95: "not supported (ENOTSUP)",
    110: "repeater did not answer (ETIMEDOUT)",
    125: "canceled (ECANCELED)",
}
ENOENT = 2
EBUSY = 16
ENODEV = 19
EINVAL = 22
ENOTSUP = 95


def status_text(status: int) -> str:
    return STATUS_NAMES.get(-status, f"error {status}")


class LinkError(RuntimeError):
    def __init__(self, message: str, status: int = 0) -> None:
        super().__init__(message)
        self.status = status


# -- Framing ----------------------------------------------------------------

SLIP_END = 0xC0
SLIP_ESC = 0xDB
SLIP_ESC_END = 0xDC
SLIP_ESC_ESC = 0xDD


def crc16(data: bytes) -> int:
    """CRC-16/XMODEM, as crc_ccitt() of openrtx/src/core/crc.c."""
    crc = 0
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else (crc << 1)
            crc &= 0xFFFF
    return crc


def slip_encode(frame: bytes) -> bytes:
    out = bytearray([SLIP_END])
    for byte in frame:
        if byte == SLIP_END:
            out += bytes([SLIP_ESC, SLIP_ESC_END])
        elif byte == SLIP_ESC:
            out += bytes([SLIP_ESC, SLIP_ESC_ESC])
        else:
            out.append(byte)
    out.append(SLIP_END)
    return bytes(out)


class SlipDecoder:
    def __init__(self) -> None:
        self.buf = bytearray()
        self.escaped = False

    def feed(self, data: bytes) -> list[bytes]:
        frames = []
        for byte in data:
            if byte == SLIP_END:
                if self.buf:
                    frames.append(bytes(self.buf))
                self.buf.clear()
                self.escaped = False
            elif self.escaped:
                self.buf.append({SLIP_ESC_END: SLIP_END,
                                 SLIP_ESC_ESC: SLIP_ESC}.get(byte, byte))
                self.escaped = False
            elif byte == SLIP_ESC:
                self.escaped = True
            else:
                self.buf.append(byte)
        return frames


def build_frame(ftype: int, seq: int, payload: bytes) -> bytes:
    body = bytes([ftype, seq]) + payload
    return body + struct.pack(">H", crc16(body))


def split_stream(decoder: "SlipDecoder", data: bytes):
    """Frames of the link, and the radio's debug text between them.

    Debug builds print on the same port: their text never contains a SLIP
    END byte, and each write ends with one. A chunk that is not a valid frame
    is that text.
    """
    frames, texts = [], []
    for chunk in decoder.feed(data):
        parsed = parse_frame(chunk)
        if parsed is None:
            texts.append(chunk)
        else:
            frames.append(parsed)
    return frames, texts


def parse_frame(frame: bytes) -> Optional[tuple[int, int, bytes]]:
    if len(frame) < 4:
        return None
    body, crc = frame[:-2], struct.unpack(">H", frame[-2:])[0]
    if crc16(body) != crc:
        return None
    return body[0], body[1], body[2:]


# -- Serial port --------------------------------------------------------------

class Port:
    """Raw serial port: pyserial when installed, else POSIX termios."""

    def __init__(self, path: str) -> None:
        self.serial = None
        self.fd = -1
        try:
            import serial  # type: ignore

            self.serial = serial.Serial(path, 115200, timeout=0.05)
        except ImportError:
            import termios
            import tty

            self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY)
            tty.setraw(self.fd)
            attrs = termios.tcgetattr(self.fd)
            attrs[3] &= ~termios.ECHO
            termios.tcsetattr(self.fd, termios.TCSANOW, attrs)

    def read(self) -> bytes:
        if self.serial is not None:
            return self.serial.read(4096)
        ready, _, _ = select.select([self.fd], [], [], 0.05)
        return os.read(self.fd, 4096) if ready else b""

    def write(self, data: bytes) -> None:
        if self.serial is not None:
            self.serial.write(data)
            return
        view = memoryview(data)
        while view:
            written = os.write(self.fd, view)
            view = view[written:]

    def close(self) -> None:
        if self.serial is not None:
            self.serial.close()
        elif self.fd >= 0:
            os.close(self.fd)


def default_port() -> str:
    for path in DEFAULT_PORTS:
        if os.path.exists(path):
            return path
    return DEFAULT_PORTS[-1]


# -- Link -----------------------------------------------------------------------

@dataclass
class Event:
    type: int
    payload: bytes


class Link:
    """Commands and responses, events to a queue, on a reader thread."""

    TIMEOUT_S = 0.5
    RETRIES = 3

    def __init__(self, path: str,
                 log: Optional[Callable[[bytes], None]] = None) -> None:
        self.port = Port(path)
        self.log = log
        self.events: queue.Queue[Event] = queue.Queue()
        self.responses: queue.Queue[tuple[int, int, bytes]] = queue.Queue()
        self.tx_done: queue.Queue[int] = queue.Queue()
        self.lock = threading.Lock()
        self.seq = 0
        self.running = True
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self) -> None:
        decoder = SlipDecoder()
        while self.running:
            try:
                data = self.port.read()
            except OSError:
                break
            frames, texts = split_stream(decoder, data)
            if self.log is not None:
                for text in texts:
                    self.log(text)
            for parsed in frames:
                ftype, seq, payload = parsed
                if ftype & RESPONSE:
                    self.responses.put(parsed)
                elif ftype == EVT_DMR_TX_DONE:
                    self.tx_done.put(struct.unpack("b", payload[:1])[0])
                else:
                    self.events.put(Event(ftype, payload))

    def command(self, cmd: int, payload: bytes = b"",
                timeout: float = TIMEOUT_S) -> bytes:
        """Send a command; return the response payload after the status."""
        with self.lock:
            for _ in range(self.RETRIES):
                self.seq = (self.seq % 255) + 1
                self.port.write(slip_encode(build_frame(cmd, self.seq,
                                                        payload)))
                deadline = time.monotonic() + timeout
                while True:
                    left = deadline - time.monotonic()
                    if left <= 0:
                        break
                    try:
                        rtype, rseq, rdata = self.responses.get(timeout=left)
                    except queue.Empty:
                        break
                    if (rtype == cmd | RESPONSE) and (rseq == self.seq):
                        status = struct.unpack("b", rdata[:1])[0]
                        if status < 0:
                            raise LinkError(status_text(status), status)
                        return rdata[1:]
        raise LinkError("no response from the radio")

    def set_events(self, mask: int) -> None:
        self.command(CMD_SET_EVENTS, bytes([mask]))

    def close(self) -> None:
        try:
            self.set_events(0)
        except (LinkError, OSError):  # Also a port gone with the radio
            pass
        self.running = False
        self.reader.join(timeout=1)
        self.port.close()

    # Requests used by several commands

    def status(self) -> dict:
        fields = struct.unpack("<BBIIhIBIBBIBIB", self.command(CMD_STATUS))
        names = ("mode", "op", "rx", "tx", "rssi", "power", "bandwidth",
                 "dmr_id", "cc", "ts", "dst", "call", "caller", "events")
        return dict(zip(names, fields))

    def send_dmr_data(self, dst: int, data: bytes, sap: int = SAP_IP,
                      group: bool = False, timeout: float = 60) -> None:
        """Send a DMR data packet and wait until it is on air."""
        self.drain_tx_done()
        self.command(CMD_SEND_DMR_DATA,
                     struct.pack("<IBB", dst, sap, 1 if group else 0) + data)
        self.wait_tx_done(timeout)

    def drain_tx_done(self) -> None:
        """Forget completions of transmissions no one waited for."""
        while not self.tx_done.empty():
            self.tx_done.get_nowait()

    def wait_tx_done(self, timeout: float) -> None:
        try:
            status = self.tx_done.get(timeout=timeout)
        except queue.Empty:
            raise LinkError("transmission did not end") from None
        if status < 0:
            raise LinkError(f"not sent: {status_text(status)}", status)


def next_events(link: Link, timeout: float = 0.1):
    """Events received so far, waiting up to timeout for the first."""
    try:
        yield link.events.get(timeout=timeout)
        while True:
            yield link.events.get_nowait()
    except queue.Empty:
        return


# -- Event decoding ---------------------------------------------------------------

def decode_data_event(payload: bytes) -> tuple[int, int, int, bool, bytes]:
    src, dst, sap, flags = struct.unpack("<IIBB", payload[:10])
    return src, dst, sap, bool(flags & 1), payload[10:]


def decode_screen_rows(payload: bytes):
    """Yield (y, [pixel values]) of a screen event; RGB565 or 0/1."""
    fmt, width, _height, first, rows = struct.unpack("<BHHHB", payload[:8])
    data = payload[8:]
    pos = 0
    for row in range(rows):
        pixels: list[int] = []
        if fmt == SCREEN_BW:
            raw = data[pos:pos + width // 8]
            pos += width // 8
            pixels = [(raw[x // 8] >> (x % 8)) & 1 for x in range(width)]
        else:
            while len(pixels) < width:
                count = data[pos]
                value = data[pos + 1] | (data[pos + 2] << 8)
                pos += 3
                pixels += [value] * count
        yield first + row, fmt, pixels


def rgb565_to_hex(value: int) -> str:
    r = (value >> 11) & 0x1F
    g = (value >> 5) & 0x3F
    b = value & 0x1F
    return f"#{(r << 3) | (r >> 2):02x}{(g << 2) | (g >> 4):02x}" \
           f"{(b << 3) | (b >> 2):02x}"


# -- Commands ------------------------------------------------------------------

def mhz(value: str) -> int:
    return int(round(float(value) * 1e6))


def cmd_ping(link: Link, args) -> None:
    version, maxlen, name = struct.unpack("<BH10s", link.command(CMD_PING))
    name = name.rstrip(b"\0").decode()
    print(f"{name}: host link v{version}, "
          f"commands up to {maxlen} bytes")


def cmd_status(link: Link, args) -> None:
    st = link.status()
    op = {0: "off", 1: "RX", 2: "TX"}.get(st["op"], "?")
    print(f"mode     {MODE_NAMES.get(st['mode'], st['mode'])} ({op})")
    print(f"RX       {st['rx'] / 1e6:.5f} MHz")
    print(f"TX       {st['tx'] / 1e6:.5f} MHz")
    print(f"RSSI     {st['rssi']} dBm")
    print(f"power    {st['power']} mW, "
          f"{'25' if st['bandwidth'] else '12.5'} kHz")
    if st["dmr_id"] or st["cc"] or st["ts"]:
        print(f"DMR      ID {st['dmr_id']}, CC{st['cc']} TS{st['ts']}, "
              f"to {st['dst']}")
        if st["call"]:
            print(f"call     from {st['caller']}")


def cmd_freq(link: Link, args) -> None:
    tx = mhz(args.tx) if args.tx else 0
    link.command(CMD_SET_FREQ, struct.pack("<II", mhz(args.rx), tx))


def cmd_mode(link: Link, args) -> None:
    link.command(CMD_SET_MODE, bytes([MODES[args.mode]]))


def cmd_dmr(link: Link, args) -> None:
    link.command(CMD_SET_DMR, bytes([args.cc, args.ts]))


def cmd_power(link: Link, args) -> None:
    link.command(CMD_SET_POWER, struct.pack("<I", args.mw))


def cmd_key(link: Link, args) -> None:
    for name in args.keys:
        press(link, name.lower(), args.long)


def press(link: Link, name: str, long_press: bool = False) -> None:
    if name not in KEYS:
        raise LinkError(f"unknown key {name}; known: {', '.join(KEYS)}")
    link.command(CMD_KEY, struct.pack("<IB", KEYS[name], 1 if long_press
                                      else 0))


def cmd_sms(link: Link, args) -> None:
    text = args.text.encode("ascii", errors="replace")
    transport = DMR_FORMATS[args.format]
    link.command(CMD_SEND_SMS, struct.pack("<BI", transport, args.dst) + text)


def cmd_keyed(link: Link, args) -> None:
    """CW, Hellschreiber or DTMF, sent by the radio's CW mode."""
    transport = {"cw": TRANSPORT_CW, "hell": TRANSPORT_HELL,
                 "dtmf": TRANSPORT_DTMF}[args.command]
    if transport == TRANSPORT_DTMF and not set(args.text) <= DTMF_DIGITS:
        raise LinkError("DTMF digits are 0-9, *, # and A-D")
    text = args.text.encode("ascii", errors="replace")
    link.command(CMD_SEND_SMS, struct.pack("<BI", transport, 0) + text)


def cmd_m17(link: Link, args) -> None:
    """M17 text message, sent by the radio's M17 mode."""
    call = args.callsign.upper().encode("ascii")
    if len(call) > 9:
        raise LinkError("M17 callsigns are up to 9 characters")
    text = args.text.encode("ascii", errors="replace")
    link.command(CMD_SEND_SMS, struct.pack("<BI", TRANSPORT_M17, 0) + call
                 + b"\0" + text)


def read_payload(args) -> bytes:
    if args.hex:
        return bytes.fromhex(args.hex)
    if args.file:
        return Path(args.file).read_bytes()
    return sys.stdin.buffer.read()


def cmd_send_data(link: Link, args) -> None:
    data = read_payload(args)
    if not 0 < len(data) <= DMR_DATA_MTU:
        raise LinkError(f"packets are 1 to {DMR_DATA_MTU} bytes")
    link.send_dmr_data(args.dst, data, args.sap, args.group)
    print(f"sent {len(data)} bytes")


def cmd_send_bursts(link: Link, args) -> None:
    data = read_payload(args)
    if len(data) % DMR_BLOCK_BYTES or not 2 <= len(data) // 12 <= MAX_BURSTS:
        raise LinkError(f"2 to {MAX_BURSTS} bursts of {DMR_BLOCK_BYTES} bytes")
    link.drain_tx_done()
    link.command(CMD_SEND_DMR_BURSTS, data)
    link.wait_tx_done(60)
    print(f"sent {len(data) // DMR_BLOCK_BYTES} bursts")


def print_event(event: Event, show_spy: bool) -> None:
    now = time.strftime("%H:%M:%S")
    if event.type == EVT_MESSAGE:
        transport, src, dst = struct.unpack("<BII", event.payload[:9])
        text = event.payload[9:].decode("ascii", errors="replace")
        print(f"{now} {TRANSPORTS.get(transport, transport)} message "
              f"{src} > {dst}: {text}")
    elif event.type == EVT_DMR_DATA:
        src, dst, sap, group, data = decode_data_event(event.payload)
        kind = "TG" if group else "ID"
        print(f"{now} DMR data {src} > {kind} {dst}, SAP {sap}, "
              f"{len(data)} bytes: {data[:32].hex()}"
              f"{'...' if len(data) > 32 else ''}")
    elif event.type == EVT_SPY and show_spy:
        direction, kind, src, dst, fid, info = struct.unpack(
            "<BBIIBB", event.payload[:12])
        frame = event.payload[12:]
        arrow = "TX" if direction else "RX"
        if kind == 0:
            print(f"{now} {arrow} voice {src} > {dst} FID 0x{fid:02x}: "
                  f"{frame.hex()}")
        else:
            bad = " bad CRC" if info & 0x80 else ""
            print(f"{now} {arrow} data burst type {info & 0x0F}{bad} "
                  f"{src} > {dst}: {frame.hex()}")


def cmd_monitor(link: Link, args) -> None:
    mask = EVENTS_MESSAGES | EVENTS_DMR_DATA
    if args.spy:
        mask |= EVENTS_SPY
    link.set_events(mask)
    print("monitoring, ctrl-C to stop", file=sys.stderr)
    while True:
        for event in next_events(link):
            print_event(event, True)
        sys.stdout.flush()


def cmd_console(link: Link, args) -> None:
    """Debug text of the radio; main() routes it to stdout."""
    if args.events:
        link.set_events(EVENTS_MESSAGES | EVENTS_DMR_DATA)
    print("radio console, ctrl-C to stop", file=sys.stderr)
    while True:
        for event in next_events(link, 0.5):
            print_event(event, False)
        sys.stdout.flush()


def cmd_spy(link: Link, args) -> None:
    link.set_events(EVENTS_SPY)
    print("spying on the DMR chip, ctrl-C to stop", file=sys.stderr)
    while True:
        for event in next_events(link):
            print_event(event, True)
        sys.stdout.flush()


# -- File transfer ---------------------------------------------------------------
#
# Stop and wait, over proprietary-SAP DMR packets:
#     | 'RF' | type (1) | transfer (2) | chunk (2) | chunks (2) | data |
# chunk 0 carries the file name; the receiver acks each chunk, the sender
# sends it again after ACK_TIMEOUT_S.

FILE_MAGIC = b"RF"
FILE_DATA = 0
FILE_ACK = 1
FILE_HEADER = struct.Struct("<2sBHHH")
FILE_CHUNK = DMR_DATA_MTU - FILE_HEADER.size
ACK_TIMEOUT_S = 15
FILE_RETRIES = 5


def wait_file_ack(link: Link, peer: int, xfer: int, chunk: int) -> bool:
    deadline = time.monotonic() + ACK_TIMEOUT_S
    while time.monotonic() < deadline:
        for event in next_events(link):
            if event.type != EVT_DMR_DATA:
                continue
            src, _dst, sap, _group, data = decode_data_event(event.payload)
            if (src != peer) or (sap != SAP_PROPRIETARY) \
                    or len(data) < FILE_HEADER.size:
                continue
            magic, ftype, fx, fc, _n = FILE_HEADER.unpack(
                data[:FILE_HEADER.size])
            if (magic, ftype, fx, fc) == (FILE_MAGIC, FILE_ACK, xfer, chunk):
                return True
    return False


def cmd_file_send(link: Link, args) -> None:
    path = Path(args.file)
    body = path.read_bytes()
    chunks = [path.name.encode()[:FILE_CHUNK]]
    chunks += [body[i:i + FILE_CHUNK] for i in range(0, len(body), FILE_CHUNK)]
    xfer = int(time.time()) & 0xFFFF
    link.set_events(EVENTS_DMR_DATA)

    for index, chunk in enumerate(chunks):
        header = FILE_HEADER.pack(FILE_MAGIC, FILE_DATA, xfer, index,
                                  len(chunks))
        for attempt in range(FILE_RETRIES):
            link.send_dmr_data(args.dst, header + chunk, SAP_PROPRIETARY)
            if wait_file_ack(link, args.dst, xfer, index):
                break
            print(f"chunk {index}: no ack, try {attempt + 2}",
                  file=sys.stderr)
        else:
            raise LinkError(f"chunk {index} not acknowledged")
        print(f"{index + 1}/{len(chunks)}", file=sys.stderr)

    print(f"sent {path.name}, {len(body)} bytes")


def cmd_file_recv(link: Link, args) -> None:
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    transfers: dict[tuple[int, int], dict[int, bytes]] = {}
    link.set_events(EVENTS_DMR_DATA)
    print("waiting for files, ctrl-C to stop", file=sys.stderr)

    while True:
        for event in next_events(link):
            if event.type != EVT_DMR_DATA:
                continue
            src, _dst, sap, _group, data = decode_data_event(event.payload)
            if sap != SAP_PROPRIETARY or len(data) < FILE_HEADER.size:
                continue
            magic, ftype, xfer, chunk, count = FILE_HEADER.unpack(
                data[:FILE_HEADER.size])
            if magic != FILE_MAGIC or ftype != FILE_DATA:
                continue

            parts = transfers.setdefault((src, xfer), {})
            parts[chunk] = data[FILE_HEADER.size:]
            ack = FILE_HEADER.pack(FILE_MAGIC, FILE_ACK, xfer, chunk, count)
            link.send_dmr_data(src, ack, SAP_PROPRIETARY)

            if len(parts) == count:
                name = Path(parts[0].decode(errors="replace")).name or "file"
                body = b"".join(parts[i] for i in range(1, count))
                (out / name).write_bytes(body)
                print(f"received {name} from {src}, {len(body)} bytes")
                del transfers[(src, xfer)]


# -- IP over DMR --------------------------------------------------------------------

TUNSETIFF = 0x400454CA
IFF_TUN = 0x0001
IFF_NO_PI = 0x1000
MOTOROLA_NET = 12


def ip_to_dmr_id(packet: bytes) -> Optional[int]:
    """DMR ID of the destination of an IPv4 packet: 12.N is radio N."""
    if len(packet) < 20 or packet[0] >> 4 != 4 or packet[16] != MOTOROLA_NET:
        return None
    return int.from_bytes(packet[17:20], "big")


def cmd_tun(link: Link, args) -> None:
    import fcntl
    import subprocess

    own = link.status()["dmr_id"]
    if own == 0:
        raise LinkError("set the radio's DMR ID first")

    fd = os.open("/dev/net/tun", os.O_RDWR)
    fcntl.ioctl(fd, TUNSETIFF, struct.pack("16sH", args.name.encode(),
                                           IFF_TUN | IFF_NO_PI))
    address = f"{MOTOROLA_NET}.{own >> 16}.{(own >> 8) & 0xFF}.{own & 0xFF}"
    for cmd in (["ip", "addr", "add", f"{address}/8", "dev", args.name],
                ["ip", "link", "set", args.name, "mtu", str(DMR_DATA_MTU),
                 "up"]):
        subprocess.run(cmd, check=True)
    print(f"{args.name}: {address}/8, radio N is {MOTOROLA_NET}.N",
          file=sys.stderr)

    link.set_events(EVENTS_DMR_DATA)
    outgoing: queue.Queue[bytes] = queue.Queue(maxsize=args.queue)

    def sender() -> None:
        while True:
            packet = outgoing.get()
            dst = ip_to_dmr_id(packet)
            if dst is None:
                continue
            try:
                link.send_dmr_data(dst, packet, SAP_IP)
            except LinkError as err:
                print(f"TX: {err}", file=sys.stderr)

    threading.Thread(target=sender, daemon=True).start()

    while True:
        ready, _, _ = select.select([fd], [], [], 0.05)
        if ready:
            packet = os.read(fd, 2048)
            if len(packet) <= DMR_DATA_MTU:
                try:
                    outgoing.put_nowait(packet)
                except queue.Full:
                    pass  # Like a router: drop, TCP backs off

        for event in next_events(link, 0):
            if event.type != EVT_DMR_DATA:
                continue
            src, dst, sap, group, data = decode_data_event(event.payload)
            if sap == SAP_IP and src != own and (dst == own or group):
                os.write(fd, data)


# -- Audio -------------------------------------------------------------------------

def cmd_audio_rx(link: Link, args) -> None:
    link.set_events(EVENTS_AUDIO)
    out = sys.stdout.buffer
    while True:
        for event in next_events(link):
            if event.type == EVT_AUDIO:
                out.write(event.payload)
        out.flush()


def send_audio_frame(link: Link, frame: bytes) -> None:
    while True:
        try:
            link.command(CMD_AUDIO, frame)
            return
        except LinkError as err:
            if err.status != -EBUSY:
                raise
            time.sleep(0.01)


def cmd_audio_tx(link: Link, args) -> None:
    source = sys.stdin.buffer
    link.command(CMD_PTT, b"\x01")
    try:
        while True:
            frame = source.read(AUDIO_BYTES)
            if len(frame) < AUDIO_BYTES:
                break
            send_audio_frame(link, frame)
    finally:
        link.command(CMD_PTT, b"\x00")


# -- Emulation window ----------------------------------------------------------------

# PC keys, as Tk names them, to radio keys
TK_KEYS = {
    **{str(d): str(d) for d in range(10)},
    "asterisk": "star", "numbersign": "hash", "Return": "enter",
    "KP_Enter": "enter", "Escape": "esc", "BackSpace": "esc", "Up": "up",
    "Down": "down", "Left": "left", "Right": "right", "m": "moni",
    "F1": "f1", "F2": "f2", "F3": "f3", "F4": "f4", "F5": "f5", "F6": "f6",
    "plus": "volup", "minus": "voldown",
}


def cmd_emulate(link: Link, args) -> None:
    import shutil
    import subprocess
    import tkinter as tk

    scale = args.scale
    root = tk.Tk()
    root.title("OpenRTX")
    image: Optional[tk.PhotoImage] = None
    label = tk.Label(root)
    label.pack()
    tk.Label(root, text="keys: digits * # Enter Esc arrows F1-F6 m (moni) "
             "+/- (volume); Shift: long press; space: PTT").pack()

    player = None
    if args.audio and shutil.which("aplay"):
        player = subprocess.Popen(["aplay", "-q", "-f", "S16_LE", "-r", "8000",
                                   "-c", "1"], stdin=subprocess.PIPE)
    recorder = None
    ptt = {"on": False, "last": 0.0}

    mask = EVENTS_SCREEN | EVENTS_MESSAGES
    if player is not None:
        mask |= EVENTS_AUDIO
    link.set_events(mask)
    link.command(CMD_SCREEN)

    def draw(y: int, fmt: int, pixels: list[int]) -> None:
        nonlocal image
        if image is None or image.width() != len(pixels) * scale:
            image = tk.PhotoImage(width=len(pixels) * scale,
                                  height=args.height * scale)
            label.configure(image=image)
        if fmt == SCREEN_BW:
            colors = ["#000000" if p else "#c8d8c0" for p in pixels]
        else:
            colors = [rgb565_to_hex(p) for p in pixels]
        row = "{" + " ".join(c for c in colors for _ in range(scale)) + "}"
        for dy in range(scale):
            image.put(row, to=(0, y * scale + dy))

    def poll() -> None:
        for event in next_events(link, 0):
            if event.type == EVT_SCREEN:
                for y, fmt, pixels in decode_screen_rows(event.payload):
                    draw(y, fmt, pixels)
            elif event.type == EVT_AUDIO and player is not None:
                player.stdin.write(event.payload)
            else:
                print_event(event, False)
        if ptt["on"]:
            pump_mic()
        root.after(20, poll)

    def pump_mic() -> None:
        if recorder is not None:
            while select.select([recorder.stdout], [], [], 0)[0]:
                frame = recorder.stdout.read(AUDIO_BYTES)
                if len(frame) == AUDIO_BYTES:
                    send_audio_frame(link, frame)
        elif time.monotonic() - ptt["last"] > PTT_KEEPALIVE_S:
            link.command(CMD_PTT, b"\x01")
            ptt["last"] = time.monotonic()

    def key_down(event) -> None:
        nonlocal recorder
        if event.keysym == "space":
            if not ptt["on"]:
                ptt["on"] = True
                ptt["last"] = time.monotonic()
                link.command(CMD_PTT, b"\x01")
                if args.mic and shutil.which("arecord"):
                    recorder = subprocess.Popen(
                        ["arecord", "-q", "-f", "S16_LE", "-r", "8000", "-c",
                         "1"], stdout=subprocess.PIPE)
            return
        name = TK_KEYS.get(event.keysym)
        if name:
            press(link, name, bool(event.state & 0x1))

    def key_up(event) -> None:
        nonlocal recorder
        if event.keysym == "space" and ptt["on"]:
            ptt["on"] = False
            link.command(CMD_PTT, b"\x00")
            if recorder is not None:
                recorder.terminate()
                recorder = None

    root.bind("<KeyPress>", key_down)
    root.bind("<KeyRelease>", key_up)
    root.after(20, poll)
    try:
        root.mainloop()
    finally:
        if ptt["on"]:
            link.command(CMD_PTT, b"\x00")
        if player is not None:
            player.terminate()


# -- Main --------------------------------------------------------------------------

# -- NVM backup and restore -------------------------------------------------

NVM_ERASE_TIMEOUT_S = 2.0  # A 4 kB sector erase of a W25Q takes up to 0.4 s
MANIFEST = "manifest.json"


@dataclass
class NvmArea:
    index: int
    name: str
    size: int
    erase_size: int
    flags: int

    @property
    def file_name(self) -> str:
        slug = "".join(c if c.isalnum() else "_" for c in self.name.lower())
        return f"{self.index:02d}-{slug.strip('_')}.bin"


def nvm_areas(link) -> list[NvmArea]:
    """The NVM areas of the radio, in the order of its table."""
    areas = []
    while True:
        try:
            info = link.command(CMD_NVM_INFO, bytes([len(areas)]))
        except LinkError as err:
            if err.status == -ENOENT:
                return areas
            raise
        size, erase_size, flags = struct.unpack("<IIB", info[:9])
        areas.append(NvmArea(len(areas), info[9:].decode(errors="replace"),
                             size, erase_size, flags))


def nvm_read(link, area: int, offset: int, count: int) -> bytes:
    data = bytearray()
    while len(data) < count:
        n = min(NVM_READ_MAX, count - len(data))
        data += link.command(CMD_NVM_READ, struct.pack(
            "<BIH", area, offset + len(data), n))
    return bytes(data)


def progress(text: str, done: int, total: int) -> None:
    print(f"\r{text}: {100 * done // max(total, 1):3d} %", end="",
          file=sys.stderr, flush=True)


def nvm_restore_area(link, area: NvmArea, image: bytes,
                     report: Callable[[str, int, int], None] = progress
                     ) -> tuple[int, int]:
    """Write image to the area, one erase unit at a time, skipping units that
    already match, and reading back each one written. Return the units
    written and skipped."""
    if not area.flags & NVM_WRITE:
        raise LinkError(f"{area.name}: the radio does not write this area")
    if len(image) != area.size:
        raise LinkError(f"{area.name}: image of {len(image)} bytes, "
                        f"area of {area.size}")
    erase = bool(area.flags & NVM_ERASE)
    unit = area.erase_size if erase else NVM_WRITE_MAX
    if erase and unit % NVM_WRITE_MAX:
        raise LinkError(f"{area.name}: erase unit {unit} is not a multiple "
                        f"of {NVM_WRITE_MAX}")

    written = skipped = 0
    for offset in range(0, area.size, unit):
        want = image[offset:offset + unit]
        if nvm_read(link, area.index, offset, len(want)) == want:
            skipped += 1
        else:
            if erase:
                link.command(CMD_NVM_ERASE, struct.pack("<BI", area.index,
                                                        offset),
                             timeout=NVM_ERASE_TIMEOUT_S)
            for page in range(0, len(want), NVM_WRITE_MAX):
                chunk = want[page:page + NVM_WRITE_MAX]
                if erase and chunk == b"\xff" * len(chunk):
                    continue
                link.command(CMD_NVM_WRITE, struct.pack(
                    "<BI", area.index, offset + page) + chunk)
            if nvm_read(link, area.index, offset, len(want)) != want:
                raise LinkError(f"{area.name}: read back differs at "
                                f"0x{offset:06x}")
            written += 1
        report(area.name, offset + len(want), area.size)
    return written, skipped


def radio_name(link) -> str:
    _, _, name = struct.unpack("<BH10s", link.command(CMD_PING))
    return name.rstrip(b"\0").decode(errors="replace")


DFU_IDS = ("0483", "df11")  # The TYT bootloader's USB IDs
DFU_WAIT_S = 10.0
USB_DEVICES = Path("/sys/bus/usb/devices")


def dfu_present(devices: Path = USB_DEVICES) -> bool:
    """A USB device with the bootloader's IDs is attached (Linux sysfs)."""
    for dev in devices.glob("*"):
        try:
            ids = ((dev / "idVendor").read_text().strip(),
                   (dev / "idProduct").read_text().strip())
        except OSError:
            continue
        if ids == DFU_IDS:
            return True
    return False


def cmd_dfu(link: Link, args) -> None:
    link.command(CMD_BOOTLOADER)
    link.running = False  # The port goes away with the radio
    if not USB_DEVICES.exists():
        print("restarting into the bootloader")
        return
    deadline = time.monotonic() + DFU_WAIT_S
    while time.monotonic() < deadline:
        if dfu_present():
            print("the radio is in DFU mode: flash it with radio_tool. It "
                  "stays in DFU mode until a firmware is written.")
            return
        time.sleep(0.2)
    raise LinkError("no DFU device appeared: if the screen stays dark, hold "
                    "PTT and side key 1 at power on and flash")


def cmd_crash(link: Link, args) -> None:
    print(link.command(CMD_CRASH_REPORT).decode(errors="replace"))


def cmd_memory(link: Link, args) -> None:
    size, free, lowest = struct.unpack("<III", link.command(CMD_MEMORY))
    if size == 0:
        print("this platform does not count its heap")
        return
    print(f"heap     {size} bytes")
    print(f"free     {free} bytes now, {lowest} at the lowest since boot")
    print(f"peak use {size - lowest} bytes")


def cmd_nvm(link: Link, args) -> None:
    for a in nvm_areas(link):
        access = ("read/write" if a.flags & NVM_WRITE else "read only")
        if a.flags & NVM_ERASE:
            access += f", erase {a.erase_size} bytes"
        print(f"{a.index:2d}  {a.name:24s} {a.size:9d} bytes  {access}")


def cmd_backup(link: Link, args) -> None:
    out = Path(args.dir)
    out.mkdir(parents=True, exist_ok=True)
    manifest = {"radio": radio_name(link),
                "time": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
                "verified": bool(args.verify), "areas": []}
    for area in nvm_areas(link):
        data = bytearray()
        for offset in range(0, area.size, NVM_READ_MAX):
            data += nvm_read(link, area.index, offset,
                             min(NVM_READ_MAX, area.size - offset))
            progress(area.name, len(data), area.size)
        print(file=sys.stderr)
        if args.verify and nvm_read(link, area.index, 0, area.size) != data:
            raise LinkError(f"{area.name}: two reads differ")
        (out / area.file_name).write_bytes(data)
        manifest["areas"].append({
            "index": area.index, "name": area.name, "size": area.size,
            "erase_size": area.erase_size, "flags": area.flags,
            "file": area.file_name,
            "sha256": hashlib.sha256(data).hexdigest()})
    (out / MANIFEST).write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"{len(manifest['areas'])} areas saved in {out}")


def cmd_restore(link: Link, args) -> None:
    src = Path(args.dir)
    manifest = json.loads((src / MANIFEST).read_text())
    saved = next((a for a in manifest["areas"]
                  if args.area in (a["name"], str(a["index"]))), None)
    if saved is None:
        raise LinkError(f"no area {args.area!r} in {src / MANIFEST}")
    area = next((a for a in nvm_areas(link) if a.name == saved["name"]),
                None)
    image = (src / saved["file"]).read_bytes()
    if hashlib.sha256(image).hexdigest() != saved["sha256"]:
        raise LinkError(f"{saved['file']} does not match its checksum")

    problems = []
    name = radio_name(link)
    if name != manifest["radio"]:
        problems.append(f"the backup is of a {manifest['radio']}, "
                        f"the radio is a {name}")
    if area is None:
        raise LinkError(f"the radio has no area {saved['name']!r}")
    if area.size != saved["size"]:
        problems.append(f"the area is {area.size} bytes, the backup "
                        f"{saved['size']}")
    if problems and not args.force:
        raise LinkError("; ".join(problems) + " (--force to write anyway)")
    if not args.yes:
        raise LinkError(f"this overwrites {area.name} on the radio: "
                        "add --yes")

    # The file system covers the flash: unmount it, or the radio refuses
    try:
        link.command(CMD_FS_UNMOUNT)
    except LinkError as err:
        if err.status not in (-ENODEV, -ENOTSUP):
            raise
    written, skipped = nvm_restore_area(link, area, image)
    print(file=sys.stderr)
    print(f"{area.name}: {written} units written, {skipped} unchanged. "
          "Restart the radio now.")


# -- Files on the radio's flash file system ----------------------------------

FS_TIMEOUT_S = 5.0  # A change may erase blocks, up to 0.4 s each on a W25Q


@dataclass
class FsEntry:
    name: str
    type: int
    size: int

    @property
    def is_dir(self) -> bool:
        return self.type == FS_TYPE_DIR


def fs_path(path: str) -> bytes:
    raw = path.encode()
    if not raw.startswith(b"/") or len(raw) > FS_PATH_MAX or b"\0" in raw:
        raise LinkError(f"{path!r}: paths start with / and have up to "
                        f"{FS_PATH_MAX} bytes")
    return raw


def fs_usage(link) -> tuple[int, int, int]:
    """Block size, block count and blocks in use of the volume."""
    return struct.unpack("<III", link.command(CMD_FS_INFO))


def fs_list(link, path: str = "/") -> list[FsEntry]:
    raw = fs_path(path)
    entries = []
    while True:
        resp = link.command(CMD_FS_LIST, struct.pack("<H", len(entries)) + raw)
        if not resp:
            return entries
        i = 0
        while i < len(resp):
            ftype, size, name_len = struct.unpack("<BIB", resp[i:i + 6])
            name = resp[i + 6:i + 6 + name_len].decode(errors="replace")
            entries.append(FsEntry(name, ftype, size))
            i += 6 + name_len


def fs_stat(link, path: str) -> FsEntry:
    ftype, size = struct.unpack("<BI", link.command(CMD_FS_STAT,
                                                    fs_path(path)))
    return FsEntry(path.rstrip("/").rsplit("/", 1)[-1] or "/", ftype, size)


def fs_read(link, path: str) -> bytes:
    raw = fs_path(path)
    data = bytearray()
    while True:
        chunk = link.command(CMD_FS_READ, struct.pack(
            "<IH", len(data), FS_READ_MAX) + raw)
        data += chunk
        if len(chunk) < FS_READ_MAX:
            return bytes(data)


def fs_write_file(link, path: str, data: bytes) -> None:
    """Write data to path in chunks; each appends at the end of the file."""
    raw = fs_path(path)
    head = struct.pack("<B", len(raw)) + raw
    offset = 0
    while True:
        chunk = data[offset:offset + FS_WRITE_MAX]
        try:
            link.command(CMD_FS_WRITE,
                         struct.pack("<I", offset) + head + chunk,
                         timeout=FS_TIMEOUT_S)
        except LinkError as err:
            # A response lost, the command sent again: the first one wrote
            if not (err.status == -EINVAL and offset > 0 and fs_stat(
                    link, path).size == offset + len(chunk)):
                raise
        offset += len(chunk)
        if offset >= len(data):
            return


def fs_put(link, path: str, data: bytes) -> None:
    """Write a file through a temporary name, so that a transfer cut short
    never replaces the file."""
    tmp = path + "~"
    fs_write_file(link, tmp, data)
    fs_rename(link, tmp, path)


def fs_rename(link, old: str, new: str) -> None:
    link.command(CMD_FS_RENAME, fs_path(old) + b"\0" + fs_path(new),
                 timeout=FS_TIMEOUT_S)


def fs_remove(link, path: str) -> None:
    link.command(CMD_FS_REMOVE, fs_path(path), timeout=FS_TIMEOUT_S)


def fs_mkdir(link, path: str) -> None:
    link.command(CMD_FS_MKDIR, fs_path(path), timeout=FS_TIMEOUT_S)


def fs_format(link) -> None:
    link.command(CMD_FS_FORMAT, FS_FORMAT_WORD, timeout=FS_TIMEOUT_S)


def fs_join(directory: str, name: str) -> str:
    return directory.rstrip("/") + "/" + name


def cmd_ls(link: Link, args) -> None:
    entry = fs_stat(link, args.path)
    if not entry.is_dir:
        print(f"{entry.size:9d}  {args.path}")
        return
    for e in sorted(fs_list(link, args.path), key=lambda e: e.name):
        size = "-" if e.is_dir else str(e.size)
        print(f"{size:>9s}  {e.name}{'/' if e.is_dir else ''}")


def cmd_get(link: Link, args) -> None:
    data = fs_read(link, args.remote)
    if args.local == "-":
        sys.stdout.buffer.write(data)
        sys.stdout.flush()
        return
    local = Path(args.local or args.remote.rsplit("/", 1)[-1])
    local.write_bytes(data)
    print(f"{args.remote}: {len(data)} bytes to {local}")


def cmd_put(link: Link, args) -> None:
    local = Path(args.local)
    remote = args.remote
    if remote.endswith("/"):
        remote += local.name
    data = local.read_bytes()
    fs_put(link, remote, data)
    print(f"{local}: {len(data)} bytes to {remote}")


def cmd_rm(link: Link, args) -> None:
    fs_remove(link, args.path)


def cmd_mkdir(link: Link, args) -> None:
    fs_mkdir(link, args.path)


def cmd_df(link: Link, args) -> None:
    block, count, used = fs_usage(link)
    print(f"{used * block} of {count * block} bytes used "
          f"({used} of {count} blocks of {block} bytes)")


def cmd_log(link: Link, args) -> None:
    paths = [LOG_PREVIOUS, LOG_CURRENT] if args.previous else [LOG_CURRENT]
    for path in paths:
        try:
            sys.stdout.write(fs_read(link, path).decode(errors="replace"))
        except LinkError as err:
            if err.status != -ENOENT:
                raise
    sys.stdout.flush()


def fs_mounted(link) -> bool:
    try:
        fs_usage(link)
    except LinkError as err:
        if err.status == -ENODEV:
            return False
        raise
    return True


def cmd_fs_format(link: Link, args) -> None:
    if not args.yes:
        raise LinkError("this erases every file on the radio's file system: "
                        "add --yes")
    # Without a volume the flash may still hold the stock codeplug
    if not fs_mounted(link) and radio_name(link) != EMULATOR_NAME:
        if args.backup is None:
            raise LinkError("the radio has no file system yet, its flash may "
                            "hold the stock codeplug: make a backup with "
                            "'backup DIR --verify' and pass --backup DIR "
                            "(or use 'migrate')")
        check_backup(link, Path(args.backup), full=args.full_compare)
    fs_format(link)
    print("file system formatted and mounted")


# -- Codeplug migration into files --------------------------------------------

EMULATOR_NAME = "Linux"          # The emulator holds no stock data
BACKUP_MAX_AGE_S = 3600          # docs/specs/flash-files.md, migration step 1
SPOT_CHECK_UNITS = 32            # Erase units of a large area compared
SMALL_AREA_MAX = 4096            # Areas compared whole (calibration, ...)


def check_backup(link, src: Path, now: Optional[float] = None,
                 full: bool = False) -> dict:
    """Refuse unless src holds a backup made with --verify in the last hour,
    of this radio, whose files match their checksums and whose areas match
    the radio: small ones whole, large ones at SPOT_CHECK_UNITS places, or
    whole with full (a read of the whole flash, as long as a backup)."""
    try:
        manifest = json.loads((src / MANIFEST).read_text())
    except (OSError, ValueError) as err:
        raise LinkError(f"no readable backup in {src}: {err}")

    problems = []
    if not manifest.get("verified"):
        problems.append("the backup was made without --verify")
    name = radio_name(link)
    if manifest.get("radio") != name:
        problems.append(f"the backup is of a {manifest.get('radio')}, "
                        f"the radio is a {name}")
    try:
        made = time.mktime(time.strptime(manifest["time"][:19],
                                         "%Y-%m-%dT%H:%M:%S"))
        age = (time.time() if now is None else now) - made
        if not 0 <= age <= BACKUP_MAX_AGE_S:
            problems.append(f"the backup is {int(age // 60)} minutes old, "
                            f"at most {BACKUP_MAX_AGE_S // 60} allowed")
    except (KeyError, ValueError):
        problems.append("the backup has no valid time")

    radio_areas = {a.name: a for a in nvm_areas(link)}
    for saved in manifest.get("areas", []):
        image = (src / saved["file"]).read_bytes()
        if hashlib.sha256(image).hexdigest() != saved["sha256"]:
            problems.append(f"{saved['file']} does not match its checksum")
            continue
        area = radio_areas.get(saved["name"])
        if area is None or area.size != len(image):
            problems.append(f"the radio's {saved['name']} differs in size")
            continue
        if area.size <= SMALL_AREA_MAX:
            offsets = [0]
            unit = area.size
        elif full:
            unit = NVM_READ_MAX
            offsets = range(0, area.size, unit)
        else:
            unit = area.erase_size or NVM_READ_MAX
            units = area.size // unit
            offsets = [(i * units // SPOT_CHECK_UNITS) * unit
                       for i in range(min(SPOT_CHECK_UNITS, units))]
        for done, offset in enumerate(offsets):
            if full and len(offsets) > 1:
                progress(f"comparing {area.name}", done, len(offsets))
            if nvm_read(link, area.index, offset, unit) != \
                    image[offset:offset + unit]:
                problems.append(f"the radio's {area.name} differs from the "
                                f"backup at 0x{offset:06x}")
                break
    if not manifest.get("areas"):
        problems.append("the backup holds no areas")
    if problems:
        raise LinkError("; ".join(problems) + ": make a new backup with "
                        "'backup DIR --verify'")
    return manifest


# Record kinds of CMD_CPS_READ: kind, record size, slots asked for (the TYT
# MD-UV3x0 maxima; a smaller codeplug ends in unused slots)
CPS_KINDS = {
    "contact": (1, 39, 10000),
    "channel": (2, 94, 3000),
    "zone": (3, 34 + 4 * CPS_ZONE_MAX, 250),
    "rxgroup": (4, 1 + 4 * CPS_RXGROUP_MAX, 250),
}


def cps_read_all(link, kind: str,
                 report: Callable[[str, int, int], None] = progress
                 ) -> list[Optional[bytes]]:
    """Every slot of a kind, None for an unused one, the trailing unused ones
    dropped. Slots of RX groups count from 1."""
    code, size, limit = CPS_KINDS[kind]
    first = 1 if kind == "rxgroup" else 0
    records: list[Optional[bytes]] = []
    pos = first
    while pos < first + limit:
        resp = link.command(CMD_CPS_READ, struct.pack("<BH", code, pos))
        count = resp[0]
        if count == 0:
            break
        for i in range(min(count, first + limit - pos)):
            entry = resp[1 + i * (1 + size):1 + (i + 1) * (1 + size)]
            records.append(bytes(entry[1:]) if entry[0] else None)
        pos += count
        report(kind + "s", pos - first, limit)
    while records and records[-1] is None:
        records.pop()
    return records


def rtxc_module():
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import rtxc_editor
    return rtxc_editor


def build_codeplug(radio: str, contacts, channels, zones) -> bytes:
    """An RTXC file of the records; unused slots become empty records, so
    indices stay as on the radio. The result is parsed back with
    rtxc_editor.py before it is returned."""
    rtxc = rtxc_module()
    doc = rtxc.Codeplug()
    doc.author = "rtxctl migrate"
    doc.description = radio
    doc.contacts = [bytearray(r or bytes(rtxc.CONTACT_SIZE)) for r in contacts]
    doc.channels = [bytearray(r or bytes(rtxc.CHANNEL_SIZE)) for r in channels]
    for rec in zones:
        if rec is None:
            doc.zones.append(rtxc.Zone("", []))
            continue
        name, count = rtxc.ZONE_HEADER.unpack_from(rec)
        members = struct.unpack_from(f"<{CPS_ZONE_MAX}i", rec,
                                     rtxc.ZONE_HEADER.size)[:count]
        doc.zones.append(rtxc.Zone(
            name.split(b"\0", 1)[0].decode(errors="replace"),
            [m for m in members if 0 <= m < len(doc.channels)]))
    data = doc.encode()
    rtxc.Codeplug.parse(data)
    return data


def build_rxgroups(groups) -> bytes:
    """Records of CPS_RXGROUP_MAX 32-bit IDs, list 1 first, 0 ending a
    shorter list (platform/drivers/CPS/cps_io_fs.h)."""
    out = bytearray()
    for rec in groups:
        count = rec[0] if rec else 0
        ids = struct.unpack_from(f"<{CPS_RXGROUP_MAX}I", rec, 1) if rec \
            else ()
        out += struct.pack(f"<{CPS_RXGROUP_MAX}I",
                           *(list(ids[:count]) + [0] * (CPS_RXGROUP_MAX - count)))
    return bytes(out)


def export_codeplug(link) -> tuple[bytes, bytes, dict]:
    """The radio's codeplug as the two files of the migration, and counts."""
    records = {}
    for kind in CPS_KINDS:
        try:
            records[kind] = cps_read_all(link, kind)
        except LinkError as err:
            if err.status != -ENOTSUP:
                raise
            records[kind] = []
        print(file=sys.stderr)
    codeplug = build_codeplug(radio_name(link), records["contact"],
                              records["channel"], records["zone"])
    counts = {k: sum(r is not None for r in v) for k, v in records.items()}
    return codeplug, build_rxgroups(records["rxgroup"]), counts


def cmd_export_codeplug(link: Link, args) -> None:
    out = Path(args.dir)
    out.mkdir(parents=True, exist_ok=True)
    codeplug, rxgroups, counts = export_codeplug(link)
    (out / "codeplug.rtxc").write_bytes(codeplug)
    (out / "rxgroups.bin").write_bytes(rxgroups)
    print(", ".join(f"{n} {k}s" for k, n in counts.items()) + f" in {out}")


def cmd_migrate(link: Link, args) -> None:
    src = Path(args.backup)
    check_backup(link, src, full=args.full_compare)
    if fs_mounted(link):
        try:
            fs_stat(link, CPS_CODEPLUG)
            raise LinkError(f"already migrated: {CPS_CODEPLUG} exists")
        except LinkError as err:
            if err.status != -ENOENT:
                raise

    codeplug, rxgroups, counts = export_codeplug(link)
    (src / "codeplug.rtxc").write_bytes(codeplug)
    (src / "rxgroups.bin").write_bytes(rxgroups)
    print(", ".join(f"{n} {k}s" for k, n in counts.items())
          + f", saved in {src}")
    if not args.yes:
        raise LinkError("checked and exported, nothing changed on the radio: "
                        "add --yes to format the whole flash and write the "
                        "codeplug files (restore the backup to go back)")

    fs_format(link)
    fs_mkdir(link, CPS_DIR)
    fs_put(link, CPS_RXGROUPS, rxgroups)
    fs_put(link, CPS_CODEPLUG, codeplug)
    for path, data in ((CPS_RXGROUPS, rxgroups), (CPS_CODEPLUG, codeplug)):
        if fs_read(link, path) != data:
            raise LinkError(f"{path} reads back differently")
    print(f"codeplug written to {CPS_CODEPLUG}: restart the radio, it reads "
          "its codeplug from the files from now on")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("-p", "--port", default=None,
                        help=f"serial port (default: {' or '.join(DEFAULT_PORTS)})")
    parser.add_argument("--log", action="store_true",
                        help="print the radio's debug text to stderr")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="check the link").set_defaults(func=cmd_ping)
    sub.add_parser("status", help="radio state").set_defaults(func=cmd_status)
    sub.add_parser("memory", help="heap use").set_defaults(func=cmd_memory)
    sub.add_parser("dfu", help="restart into the bootloader, to flash"
                   ).set_defaults(func=cmd_dfu)
    sub.add_parser("crash", help="why the radio last restarted"
                   ).set_defaults(func=cmd_crash)
    sub.add_parser("nvm", help="list the NVM areas").set_defaults(func=cmd_nvm)

    p = sub.add_parser("backup", help="save every NVM area to a directory")
    p.add_argument("dir")
    p.add_argument("--verify", action="store_true",
                   help="read each area twice and compare")
    p.set_defaults(func=cmd_backup)

    p = sub.add_parser("ls", help="list a directory of the file system")
    p.add_argument("path", nargs="?", default="/")
    p.set_defaults(func=cmd_ls)

    p = sub.add_parser("get", help="copy a file from the radio")
    p.add_argument("remote")
    p.add_argument("local", nargs="?", default=None,
                   help="destination, - for stdout (default: the file name)")
    p.set_defaults(func=cmd_get)

    p = sub.add_parser("put", help="copy a file to the radio")
    p.add_argument("local")
    p.add_argument("remote", help="destination path; ending in / keeps the "
                   "file name")
    p.set_defaults(func=cmd_put)

    p = sub.add_parser("rm", help="remove a file or an empty directory")
    p.add_argument("path")
    p.set_defaults(func=cmd_rm)

    p = sub.add_parser("mkdir", help="create a directory")
    p.add_argument("path")
    p.set_defaults(func=cmd_mkdir)

    sub.add_parser("df", help="space of the file system"
                   ).set_defaults(func=cmd_df)

    p = sub.add_parser("log", help="print the radio's log file")
    p.add_argument("--previous", action="store_true",
                   help="also the file before the current one")
    p.set_defaults(func=cmd_log)

    p = sub.add_parser("fs-format", help="erase the file system and start "
                       "an empty one")
    p.add_argument("--yes", action="store_true",
                   help="confirm: every file is lost")
    p.add_argument("--backup", default=None,
                   help="a verified backup of the radio, needed while it has "
                   "no file system")
    p.add_argument("--full-compare", action="store_true",
                   help="compare the whole flash with the backup, not 32 "
                   "places (as long as reading a backup)")
    p.set_defaults(func=cmd_fs_format)

    p = sub.add_parser("export-codeplug", help="save the radio's codeplug as "
                       "the files of the migration")
    p.add_argument("dir")
    p.set_defaults(func=cmd_export_codeplug)

    p = sub.add_parser("migrate", help="move the codeplug into files, after "
                       "'backup DIR --verify'")
    p.add_argument("--backup", required=True,
                   help="the backup directory, made in the last hour")
    p.add_argument("--yes", action="store_true",
                   help="format the whole flash and write the files")
    p.add_argument("--full-compare", action="store_true",
                   help="compare the whole flash with the backup, not 32 "
                   "places (as long as reading a backup)")
    p.set_defaults(func=cmd_migrate)

    p = sub.add_parser("restore", help="write one NVM area from a backup")
    p.add_argument("dir")
    p.add_argument("area", help="area name or index, as 'nvm' lists them")
    p.add_argument("--yes", action="store_true",
                   help="really overwrite the area")
    p.add_argument("--force", action="store_true",
                   help="write a backup of another radio or area size")
    p.set_defaults(func=cmd_restore)

    p = sub.add_parser("freq", help="set the frequency, in MHz")
    p.add_argument("rx")
    p.add_argument("tx", nargs="?", help="TX frequency, default the RX one")
    p.set_defaults(func=cmd_freq)

    p = sub.add_parser("mode", help="set the operating mode")
    p.add_argument("mode", choices=sorted(MODES))
    p.set_defaults(func=cmd_mode)

    p = sub.add_parser("dmr", help="set the DMR colour code and timeslot")
    p.add_argument("--cc", type=int, required=True, choices=range(16))
    p.add_argument("--ts", type=int, required=True, choices=(1, 2))
    p.set_defaults(func=cmd_dmr)

    p = sub.add_parser("power", help="set the TX power, in mW")
    p.add_argument("mw", type=int)
    p.set_defaults(func=cmd_power)

    p = sub.add_parser("key", help="press keys: 0-9 star hash enter esc up "
                       "down left right moni f1-f6 volup voldown")
    p.add_argument("keys", nargs="+")
    p.add_argument("--long", action="store_true", help="long press")
    p.set_defaults(func=cmd_key)

    p = sub.add_parser("sms", help="send a DMR text message")
    p.add_argument("dst", type=int)
    p.add_argument("text")
    p.add_argument("-f", "--format", choices=DMR_FORMATS, default="tms",
                   help="message format: tms (Motorola, default), standard "
                   "(AnyTone DMR Standard), etsi, hytera, defined")
    p.set_defaults(func=cmd_sms)

    p = sub.add_parser("m17", help="send an M17 text message")
    p.add_argument("callsign", help="destination; ALL for a broadcast")
    p.add_argument("text")
    p.set_defaults(func=cmd_m17)

    for name, helptext in (
            ("cw", "send text in Morse (the radio's CW settings)"),
            ("hell", "send text in Hellschreiber, for fldigi or a waterfall"),
            ("dtmf", "send DTMF digits: 0-9 * # A-D")):
        p = sub.add_parser(name, help=helptext)
        p.add_argument("text")
        p.set_defaults(func=cmd_keyed)

    for name, func, helptext in (
            ("send-data", cmd_send_data, "send a DMR data packet"),
            ("send-bursts", cmd_send_bursts,
             "send raw 12-byte bursts: a data header, then rate 1/2 blocks")):
        p = sub.add_parser(name, help=helptext)
        if func is cmd_send_data:
            p.add_argument("dst", type=int)
            p.add_argument("--sap", type=int, default=SAP_IP)
            p.add_argument("--group", action="store_true")
        source = p.add_mutually_exclusive_group()
        source.add_argument("--hex")
        source.add_argument("--file")
        p.set_defaults(func=func)

    p = sub.add_parser("monitor", help="print received messages and packets")
    p.add_argument("--spy", action="store_true",
                   help="also voice frames and data bursts")
    p.set_defaults(func=cmd_monitor)

    p = sub.add_parser("console", help="print the debug text of debug builds")
    p.add_argument("--events", action="store_true",
                   help="also received messages and packets")
    p.set_defaults(func=cmd_console)

    sub.add_parser("spy", help="print the voice frames and data bursts of "
                   "the DMR chip").set_defaults(func=cmd_spy)

    p = sub.add_parser("file-send", help="send a file over DMR data")
    p.add_argument("dst", type=int)
    p.add_argument("file")
    p.set_defaults(func=cmd_file_send)

    p = sub.add_parser("file-recv", help="receive files over DMR data")
    p.add_argument("--out", default=".")
    p.set_defaults(func=cmd_file_recv)

    p = sub.add_parser("tun", help="IP over DMR on a TUN interface (root)")
    p.add_argument("--name", default="dmr0")
    p.add_argument("--queue", type=int, default=8,
                   help="packets queued for the air before dropping")
    p.set_defaults(func=cmd_tun)

    p = sub.add_parser("emulate", help="screen, keys and audio in a window")
    p.add_argument("--scale", type=int, default=3)
    p.add_argument("--height", type=int, default=128, help="screen height")
    p.add_argument("--audio", action="store_true",
                   help="play received digital voice (aplay)")
    p.add_argument("--mic", action="store_true",
                   help="transmit the PC microphone on PTT (arecord)")
    p.set_defaults(func=cmd_emulate)

    sub.add_parser("audio-rx", help="received digital voice to stdout, "
                   "S16_LE 8 kHz").set_defaults(func=cmd_audio_rx)
    sub.add_parser("audio-tx", help="transmit stdin, S16_LE 8 kHz, in DMR "
                   "or DMR2").set_defaults(func=cmd_audio_tx)
    return parser


def write_text(stream):
    def write(text: bytes) -> None:
        stream.write(text.decode("utf-8", errors="replace"))
        stream.flush()
    return write


def main(argv: Optional[list[str]] = None) -> int:
    args = build_parser().parse_args(argv)

    log = None
    if args.command == "console":
        log = write_text(sys.stdout)
    elif args.log:
        log = write_text(sys.stderr)

    link = Link(args.port or default_port(), log)
    try:
        args.func(link, args)
    except LinkError as err:
        print(f"Error: {err}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        pass
    finally:
        link.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
