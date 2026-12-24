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
CMD_SET_RSSI_CAL = 0x0B
CMD_SET_SQUELCH = 0x0C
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
CMD_SCAN = 0x60
CMD_DUAL_WATCH = 0x61

EVT_MESSAGE = 0x40
EVT_DMR_DATA = 0x41
EVT_DMR_TX_DONE = 0x42
EVT_SPY = 0x43
EVT_SCREEN = 0x44
EVT_AUDIO = 0x45
EVT_SCAN = 0x46
EVT_DUAL_WATCH = 0x4B

EVENTS_MESSAGES = 0x01
EVENTS_DMR_DATA = 0x02
EVENTS_SPY = 0x04
EVENTS_SCREEN = 0x08
EVENTS_AUDIO = 0x10
EVENTS_SCAN = 0x20
EVENTS_DUAL_WATCH = 0x40

# HOSTLINK_CMD_DUAL_WATCH operations, enum hostlinkDualOp
DUAL_STATUS = 0
DUAL_SELECT = 1
DUAL_ENABLE = 2
DUAL_GET = 3
DUAL_SET = 4
DUAL_MODES = {"switch": 0, "stay": 1}
# enum dualEvent
DUAL_EVENTS = {0: "side", 1: "hold", 2: "home", 3: "alert", 4: "settings"}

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

# enum hostlinkScanOp, openrtx/include/core/hostlink_scan.h
SCAN_STATUS = 0x00
SCAN_START = 0x01
SCAN_STOP = 0x02
SCAN_DELETE = 0x03
SCAN_SKIP_GET = 0x04
SCAN_SKIP_SET = 0x05
SCAN_SKIP_CLEAR = 0x06
SCAN_SETTINGS_GET = 0x07
SCAN_SETTINGS_SET = 0x08
SCAN_PRIORITY_GET = 0x09
SCAN_PRIORITY_SET = 0x0A
SCAN_NO_CHANNEL = 0xFFFF
SCAN_STATUS_FORMAT = "<BBIHIBB"
SCAN_SETTINGS_FORMAT = "<BBHHIIH5HB"
SCAN_LISTEN_KINDS = ("fm", "tone", "dmr", "m17", "ysf")
SCAN_STATES = ("idle", "seeking", "stopped")
SCAN_RESUMES = ("carrier", "time", "never")
SCAN_PTTS = ("start", "stay")
SCAN_FLAG_VFO = 0x01
SCAN_FLAG_PRIORITY = 0x02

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
    2: "no such NVM area (ENOENT)",
    5: "error (EIO)",
    11: "try again (EAGAIN)",
    12: "out of memory (ENOMEM)",
    16: "busy (EBUSY)",
    22: "invalid argument (EINVAL)",
    34: "out of range (ERANGE)",
    95: "not supported (ENOTSUP)",
    110: "repeater did not answer (ETIMEDOUT)",
    125: "canceled (ECANCELED)",
}
ENOENT = 2
EBUSY = 16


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
        return parse_status(self.command(CMD_STATUS))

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

def decode_scan_status(payload: bytes) -> dict:
    """SCAN status, or the payload of its event."""
    state, flags, position, channel, freq, deleted, skipped = struct.unpack(
        SCAN_STATUS_FORMAT, payload)
    return {
        "state": SCAN_STATES[state] if state < len(SCAN_STATES) else state,
        "list": "vfo" if flags & SCAN_FLAG_VFO else "channels",
        "priority": bool(flags & SCAN_FLAG_PRIORITY),
        "position": position,
        "channel": None if channel == SCAN_NO_CHANNEL else channel + 1,
        "rx_frequency": freq, "deleted": deleted, "skipped": skipped,
    }


def format_scan_status(st: dict) -> str:
    if st["state"] == "idle":
        return f"scan idle, {st['skipped']} channels marked to skip"
    where = (f"channel {st['channel']}" if st["channel"] is not None
             else f"entry {st['position']}")
    prio = ", priority" if st["priority"] else ""
    return (f"scan {st['state']} on {where} ({st['list']}{prio}), "
            f"{st['rx_frequency'] / 1e6:.5f} MHz, {st['deleted']} deleted")


def decode_scan_settings(payload: bytes) -> dict:
    v = struct.unpack(SCAN_SETTINGS_FORMAT, payload)
    resume, ptt, hang, dwell, lower, upper, guard = v[:7]
    s = {"resume": SCAN_RESUMES[resume], "ptt": SCAN_PTTS[ptt],
         "hang": hang / 1000, "dwell": dwell / 1000,
         "lower": lower, "upper": upper, "guard": guard,
         "priority_on_stop": bool(v[12])}
    for name, ms in zip(SCAN_LISTEN_KINDS, v[7:12]):
        s["listen_" + name] = ms
    return s


def encode_scan_settings(s: dict) -> bytes:
    return struct.pack(SCAN_SETTINGS_FORMAT,
                       SCAN_RESUMES.index(s["resume"]),
                       SCAN_PTTS.index(s["ptt"]),
                       round(s["hang"] * 1000), round(s["dwell"] * 1000),
                       s["lower"], s["upper"], s["guard"],
                       *(s["listen_" + k] for k in SCAN_LISTEN_KINDS),
                       int(s["priority_on_stop"]))


def mhz_to_hz(mhz: float) -> int:
    return round(mhz * 1e6)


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

STATUS_FORMAT = "<BBIIhIBIBBIBIB"
STATUS_FIELDS = ("mode", "op", "rx", "tx", "rssi", "power", "bandwidth",
                 "dmr_id", "cc", "ts", "dst", "call", "caller", "events")
# Appended by radios with the dBm squelch; older firmware stops before
STATUS_RSSI_FORMAT = "<hbbb"
STATUS_RSSI_FIELDS = ("raw_rssi", "squelch", "offset_vhf", "offset_uhf")
RSSI_OFFSET_MAX = 50
UHF_START_HZ = 300_000_000


def parse_status(payload: bytes) -> dict:
    """STATUS response: the common fields, and the RSSI calibration ones
    when the firmware sends them."""
    size = struct.calcsize(STATUS_FORMAT)
    st = dict(zip(STATUS_FIELDS, struct.unpack(STATUS_FORMAT,
                                               payload[:size])))
    extra = payload[size:size + struct.calcsize(STATUS_RSSI_FORMAT)]
    if len(extra) == struct.calcsize(STATUS_RSSI_FORMAT):
        st.update(zip(STATUS_RSSI_FIELDS,
                      struct.unpack(STATUS_RSSI_FORMAT, extra)))
    return st


def measured_offsets(st: dict, raw_readings: list, level: float) -> tuple:
    """Offsets after a measurement against a generator at `level` dBm on
    the RX frequency of `st`: that band's offset makes the mean raw reading
    read `level`, the other band's stays."""
    if not raw_readings:
        raise LinkError("no RSSI reading")
    offset = round(level - sum(raw_readings) / len(raw_readings))
    if abs(offset) > RSSI_OFFSET_MAX:
        raise LinkError(f"offset {offset} dB is beyond +-{RSSI_OFFSET_MAX}: "
                        "check the generator level and the frequency")
    if st["rx"] < UHF_START_HZ:
        return offset, st["offset_uhf"]
    return st["offset_vhf"], offset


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
    if "raw_rssi" in st:
        print(f"         {st['raw_rssi']} dBm before the offset "
              f"(VHF {st['offset_vhf']:+d} dB, UHF {st['offset_uhf']:+d} dB)")
        print(f"squelch  {st['squelch']} dBm")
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


def parse_dual_status(payload: bytes) -> dict:
    """Response of DUAL_STATUS, also the DUAL_WATCH event after its byte."""
    (side, on, mode, away, last, count, quiet, interval, mem, index, rx, tx,
     opmode) = struct.unpack("<BBBBBBHHBHIIB", payload[:22])
    return {"side": "AB"[side & 1], "on": bool(on),
            "mode": "stay" if mode else "switch", "away": bool(away),
            "last": DUAL_EVENTS.get(last, last), "count": count,
            "quiet_ms": quiet, "interval_ms": interval, "other_mem": bool(mem),
            "other_index": index, "other_rx": rx, "other_tx": tx,
            "other_mode": MODE_NAMES.get(opmode, opmode)}


def format_dual_status(st: dict) -> str:
    other = "AB"[st["side"] == "A"]
    where = (f"channel {st['other_index'] + 1}" if st["other_mem"]
             else "VFO")
    return (f"side {st['side']} shown; dual watch "
            f"{'on' if st['on'] else 'off'}, {st['mode']}, quiet "
            f"{st['quiet_ms'] / 1000:g} s, interval "
            f"{st['interval_ms'] / 1000:g} s; {other}: {where} "
            f"{st['other_rx'] / 1e6:.5f} MHz {st['other_mode']}"
            f"{', receiving there' if st['away'] else ''}; last change "
            f"{st['last']} (#{st['count']})")


DUAL_ALERTS = {"once": 0, "every": 1, "never": 2}
DUAL_PTTS = {"shown": 0, "heard": 1}
DUAL_SETTINGS_FORMAT = "<BBHHHHBB"


def parse_dual_settings(payload: bytes) -> dict:
    """Response of DUAL_GET: times in seconds, choices by name."""
    on, mode, quiet, interval, hold, settle, alert, ptt = struct.unpack(
        DUAL_SETTINGS_FORMAT, payload[:12])
    names = {v: k for k, v in DUAL_ALERTS.items()}
    return {"on": "on" if on else "off", "mode": "stay" if mode else "switch",
            "quiet": quiet / 1000, "interval": interval / 1000,
            "hold": hold / 1000, "settle": settle / 1000,
            "alert": names.get(alert, "once"),
            "ptt": "heard" if ptt else "shown"}


def build_dual_settings(st: dict) -> bytes:
    """Payload of DUAL_SET after the operation byte."""
    return struct.pack(DUAL_SETTINGS_FORMAT, st["on"] == "on",
                       DUAL_MODES[st["mode"]], round(st["quiet"] * 1000),
                       round(st["interval"] * 1000), round(st["hold"] * 1000),
                       round(st["settle"] * 1000), DUAL_ALERTS[st["alert"]],
                       DUAL_PTTS[st["ptt"]])


def format_dual_settings(st: dict) -> str:
    return (f"dual watch {st['on']}, {st['mode']}, quiet {st['quiet']:g} s, "
            f"interval {st['interval']:g} s, hold {st['hold']:g} s, settle "
            f"{st['settle'] * 1000:g} ms, alert {st['alert']}, PTT while "
            f"holding on the side {st['ptt']}")


def cmd_dual(link: Link, args) -> None:
    """A/B sides and dual watch."""
    op = args.op
    if op == "status":
        st = parse_dual_status(link.command(CMD_DUAL_WATCH,
                                            bytes([DUAL_STATUS])))
        print(format_dual_status(st))
    elif op in ("a", "b"):
        link.command(CMD_DUAL_WATCH, bytes([DUAL_SELECT, op == "b"]))
    elif op in ("on", "off"):
        link.command(CMD_DUAL_WATCH, bytes([DUAL_ENABLE, op == "on"]))
    elif op == "get":
        print(format_dual_settings(parse_dual_settings(
            link.command(CMD_DUAL_WATCH, bytes([DUAL_GET])))))
    elif op == "set":
        st = parse_dual_settings(link.command(CMD_DUAL_WATCH,
                                              bytes([DUAL_GET])))
        for name in ("on", "mode", "quiet", "interval", "hold", "settle",
                     "alert", "ptt"):
            value = getattr(args, name)
            if value is not None:
                st[name] = value
        link.command(CMD_DUAL_WATCH, bytes([DUAL_SET])
                     + build_dual_settings(st))
    elif op == "monitor":
        link.set_events(EVENTS_DUAL_WATCH)
        print("dual watch changes, ctrl-C to stop", file=sys.stderr)
        while True:
            for event in next_events(link):
                print_event(event, False)
            sys.stdout.flush()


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
    elif event.type == EVT_DUAL_WATCH:
        st = parse_dual_status(event.payload[1:])
        print(f"{now} dual watch "
              f"{DUAL_EVENTS.get(event.payload[0], event.payload[0])}: "
              f"{format_dual_status(st)}")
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
    elif event.type == EVT_SCAN:
        print(f"{now} {format_scan_status(decode_scan_status(event.payload))}")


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


def cmd_rssi_cal(link: Link, args) -> None:
    if args.measure is not None:
        st = link.status()
        if "raw_rssi" not in st:
            raise LinkError("this firmware does not report the raw RSSI")
        readings = []
        for _ in range(args.samples):
            readings.append(link.status()["raw_rssi"])
            time.sleep(0.2)
        vhf, uhf = measured_offsets(st, readings, args.measure)
        print(f"mean raw RSSI {sum(readings) / len(readings):.1f} dBm "
              f"over {len(readings)} readings")
    elif (args.vhf is None) or (args.uhf is None):
        raise LinkError("give both offsets, or --measure DBM")
    else:
        vhf, uhf = args.vhf, args.uhf
    link.command(CMD_SET_RSSI_CAL, struct.pack("<bb", vhf, uhf))
    print(f"offsets  VHF {vhf:+d} dB, UHF {uhf:+d} dB")


def cmd_squelch(link: Link, args) -> None:
    link.command(CMD_SET_SQUELCH, struct.pack("<b", args.dbm))


def cmd_scan(link: Link, args) -> None:
    action = args.action
    if action == "status":
        print(format_scan_status(decode_scan_status(
            link.command(CMD_SCAN, bytes([SCAN_STATUS])))))
    elif action == "start":
        payload = bytes([SCAN_START, 0 if args.list == "mem" else 1])
        if (args.lower is not None) or (args.upper is not None):
            if (args.list != "vfo") or None in (args.lower, args.upper):
                raise LinkError("edges need a vfo scan and both of them")
            payload += struct.pack("<II", mhz_to_hz(args.lower),
                                   mhz_to_hz(args.upper))
        link.command(CMD_SCAN, payload)
    elif action == "stop":
        link.command(CMD_SCAN, bytes([SCAN_STOP]))
    elif action == "delete":
        link.command(CMD_SCAN, bytes([SCAN_DELETE]))
    elif action == "skip":
        ch = struct.pack("<H", args.channel - 1)
        if args.value is not None:
            link.command(CMD_SCAN, bytes([SCAN_SKIP_SET]) + ch
                         + bytes([args.value == "on"]))
        skip = link.command(CMD_SCAN, bytes([SCAN_SKIP_GET]) + ch)[0]
        print(f"channel {args.channel} {'skipped' if skip else 'scanned'}")
    elif action == "skip-clear":
        link.command(CMD_SCAN, bytes([SCAN_SKIP_CLEAR]))
    elif action == "settings":
        s = decode_scan_settings(link.command(CMD_SCAN,
                                              bytes([SCAN_SETTINGS_GET])))
        keys = ("resume", "ptt", "hang", "dwell", "guard") + tuple(
            "listen_" + k for k in SCAN_LISTEN_KINDS)
        changes = {k: getattr(args, k) for k in keys
                   if getattr(args, k) is not None}
        if args.priority_on_stop is not None:
            changes["priority_on_stop"] = args.priority_on_stop == 'yes'
        for k in ("lower", "upper"):
            if getattr(args, k) is not None:
                changes[k] = mhz_to_hz(getattr(args, k))
        if changes:
            s.update(changes)
            link.command(CMD_SCAN, bytes([SCAN_SETTINGS_SET])
                         + encode_scan_settings(s))
        edges = ("band of the VFO" if 0 in (s["lower"], s["upper"]) else
                 f"{s['lower'] / 1e6:.4f} - {s['upper'] / 1e6:.4f} MHz")
        print(f"resume {s['resume']}, hang {s['hang']:.1f} s, dwell "
              f"{s['dwell']:.1f} s, PTT {s['ptt']}, VFO edges {edges}")
        listen = ", ".join(f"{k} {s['listen_' + k]}" for k in
                           SCAN_LISTEN_KINDS)
        print(f"guard {s['guard']} ms, listen ms: {listen}, priority on a "
              f"stop {'yes' if s['priority_on_stop'] else 'no'}")
    elif action == "priority":
        ch, interval = struct.unpack("<HB", link.command(
            CMD_SCAN, bytes([SCAN_PRIORITY_GET])))
        if (args.channel is not None) or (args.interval is not None):
            if args.channel is not None:
                ch = (SCAN_NO_CHANNEL if args.channel == "none"
                      else int(args.channel) - 1)
            if args.interval is not None:
                interval = args.interval
            link.command(CMD_SCAN, bytes([SCAN_PRIORITY_SET])
                         + struct.pack("<HB", ch, interval))
        name = "none" if ch == SCAN_NO_CHANNEL else f"channel {ch + 1}"
        print(f"priority {name}, every {interval} s")
    elif action == "watch":
        link.set_events(EVENTS_SCAN)
        print("scan events, ctrl-C to stop", file=sys.stderr)
        while True:
            for event in next_events(link):
                print_event(event, False)
            sys.stdout.flush()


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
                "time": time.strftime("%Y-%m-%dT%H:%M:%S%z"), "areas": []}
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

    written, skipped = nvm_restore_area(link, area, image)
    print(file=sys.stderr)
    print(f"{area.name}: {written} units written, {skipped} unchanged. "
          "Restart the radio now.")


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

    p = sub.add_parser("rssi-cal", help="set the RSSI offsets of VHF and "
                       "UHF in dB, or measure the one of the RX band")
    p.add_argument("vhf", type=int, nargs="?")
    p.add_argument("uhf", type=int, nargs="?")
    p.add_argument("--measure", type=float, metavar="DBM",
                   help="generator level at the antenna on the RX frequency")
    p.add_argument("--samples", type=int, default=10,
                   help="readings to average (default 10, 0.2 s apart)")
    p.set_defaults(func=cmd_rssi_cal)

    p = sub.add_parser("squelch", help="set the squelch, in dBm "
                       "(-127 to -61)")
    p.add_argument("dbm", type=int)
    p.set_defaults(func=cmd_squelch)

    p = sub.add_parser("scan", help="channel scan: status, start, stop, "
                       "delete, skip, settings, priority, watch")
    scan = p.add_subparsers(dest="action", required=True)
    scan.add_parser("status", help="what the scan does")
    q = scan.add_parser("start", help="start on the main screen of the list")
    q.add_argument("list", choices=("mem", "vfo"))
    q.add_argument("--lower", type=float, metavar="MHZ",
                   help="VFO lower edge, saved in the settings")
    q.add_argument("--upper", type=float, metavar="MHZ")
    scan.add_parser("stop", help="end the scan, as ESC")
    scan.add_parser("delete", help="leave the tuned channel out of this scan")
    q = scan.add_parser("skip", help="show or mark a channel to skip")
    q.add_argument("channel", type=int, help="channel number, from 1")
    q.add_argument("value", nargs="?", choices=("on", "off"))
    scan.add_parser("skip-clear", help="unmark every channel")
    q = scan.add_parser("settings", help="show or change the scan settings")
    q.add_argument("--resume", choices=SCAN_RESUMES)
    q.add_argument("--ptt", choices=SCAN_PTTS,
                   help="PTT while seeking: back to the start, or stay")
    q.add_argument("--hang", type=float, metavar="S")
    q.add_argument("--dwell", type=float, metavar="S")
    q.add_argument("--lower", type=float, metavar="MHZ",
                   help="VFO lower edge, 0 for the band")
    q.add_argument("--upper", type=float, metavar="MHZ")
    q.add_argument("--guard", type=int, metavar="MS",
                   help="activity ignored after a retune, 20-300")
    for k in SCAN_LISTEN_KINDS:
        q.add_argument("--listen-" + k, type=int, metavar="MS",
                       help=f"listening time on {k.upper()} channels, "
                       "20-1000")
    q.add_argument("--priority-on-stop", choices=("yes", "no"),
                   help="look at the priority while stopped too")
    q = scan.add_parser("priority", help="show or set the priority channel")
    q.add_argument("channel", nargs="?", help="channel number, or none")
    q.add_argument("--interval", type=int, metavar="S", help="1 - 30 s")
    scan.add_parser("watch", help="print the scan stops and resumes")
    p.set_defaults(func=cmd_scan)
    p = sub.add_parser("dual", help="A/B sides and dual watch: status, show "
                       "side a or b, on, off, get or set the settings, "
                       "monitor the changes")
    p.add_argument("op", choices=["status", "a", "b", "on", "off", "get",
                                  "set", "monitor"])
    p.add_argument("--on", choices=["on", "off"], help="set: dual watch")
    p.add_argument("--mode", choices=list(DUAL_MODES),
                   help="set: on a signal on the other side, switch to it "
                   "or stay and beep")
    p.add_argument("--quiet", type=float,
                   help="set: seconds the side shown is quiet before peeks "
                   "(0.5-10, 0.1 steps)")
    p.add_argument("--interval", type=float,
                   help="set: seconds between peeks (0.5-10, 0.1 steps)")
    p.add_argument("--hold", type=float,
                   help="set: switch mode, seconds on the other side after "
                   "its signal drops (0.5-10, 0.1 steps)")
    p.add_argument("--settle", type=float,
                   help="set: seconds after a retune before the receiver is "
                   "trusted (0.03-0.5, 0.01 steps)")
    p.add_argument("--alert", choices=list(DUAL_ALERTS),
                   help="set: stay mode, beep once per signal, on every "
                   "peek, or never")
    p.add_argument("--ptt", choices=list(DUAL_PTTS),
                   help="set: PTT while holding the other side transmits on "
                   "the side shown, or on the side heard")
    p.set_defaults(func=cmd_dual)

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
