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
    rtxctl.py pocsag 1234 "hello"
    rtxctl.py hell "CQ DE OM1ABC"
    rtxctl.py dtmf "*12345#"
    rtxctl.py monitor
    rtxctl.py spy
    rtxctl.py file-send 2308094 photo.jpg
    rtxctl.py file-recv
    rtxctl.py xfer-send 2308094 /share/Zone.zone.csv --wait
    rtxctl.py zone-export 1
    rtxctl.py zone-import /inbox/Zone.zone.csv
    sudo rtxctl.py tun
    rtxctl.py emulate
    rtxctl.py audio-rx | aplay -f S16_LE -r 8000 -c 1
    arecord -f S16_LE -r 8000 -c 1 | rtxctl.py audio-tx
    rtxctl.py memory
    rtxctl.py dfu
    rtxctl.py crash
    rtxctl.py stacks
    rtxctl.py sstv-status
    rtxctl.py sstv-save picture.png --wait
    rtxctl.py sstv-settings --speaker on
    rtxctl.py sstv-send --file photo.png
    rtxctl.py sstv-settings --save on --keep 20
    rtxctl.py sstv-list
    rtxctl.py sstv-save picture.png --saved latest
    rtxctl.py sstv-save pictures/ --saved all
    rtxctl.py sstv-delete 00017_20261224-1530_m1.bmp
    rtxctl.py nvm
    rtxctl.py backup backups/2026-12-23
    rtxctl.py restore backups/2026-12-23 "External flash" --yes
    rtxctl.py ls /log
    rtxctl.py get /log/current.txt
    rtxctl.py put notes.txt /notes.txt
    rtxctl.py userdb-build user.csv users.bin --prefix 231
    rtxctl.py userdb-import user.csv --prefix 231
    rtxctl.py log
    rtxctl.py backup backups/2026-12-24 --verify
    rtxctl.py migrate --backup backups/2026-12-24 --yes
    rtxctl.py serve --app
    rtxctl.py run scripts/examples/rtxctl/memo_test.txt
    rtxctl.py script run scripts/examples/automation/msglog.rtx
    rtxctl.py kiss --aprs        # KISS TNC: a pty and TCP port 8001

A command file for `run` holds one rtxctl command a line, plus DELAY <s>,
LOOP <n> ... END, IF <command> ... ELSE ... END, ECHO <text> and STOP; see
scripts/rtxctl_script.py.

With -p udp the radio is reached over USB Network. It asks for the network
password set on it, which comes from OPENRTX_PASSWORD, from the first line of
the file OPENRTX_PASSWORD_FILE, or from a prompt.
"""

from __future__ import annotations

import argparse
import binascii
import calendar
import contextlib
import csv
import getpass
import io
import hashlib
import hmac
import json
import os
import queue
import random
import re
import select
import socket
import struct
import sys
import threading
import time
import unicodedata
import wave
import zlib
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
CMD_TRACE = 0x6B
CMD_KISS = 0x6C
KISS_START = 0x00
KISS_STOP = 0x01
KISS_SEND = 0x02
KISS_STATUS = 0x03
KISS_STARTED = 0x01
KISS_TX_ALLOWED = 0x02
CMD_XFER = 0x6D
CMD_SCRIPT = 0x6E   # core/hostlink_script.h
SCRIPT_STATUS, SCRIPT_LIST, SCRIPT_START, SCRIPT_CHECK, SCRIPT_STOP, \
    SCRIPT_AUTOSTART, SCRIPT_CLEAR, SCRIPT_OUTPUT = range(8)
CMD_CHANNEL = 0x6F
CMD_SAVE_CHANNEL = 0x73
SAVE_ZONE = 0x01
CMD_SONDE = 0x70
CMD_HOTSPOT = 0x74
HOTSPOT_START = 0x00
HOTSPOT_STOP = 0x01
HOTSPOT_SEND = 0x02
HOTSPOT_STATUS = 0x03
HOTSPOT_STARTED = 0x01
HOTSPOT_TX_ALLOWED = 0x02
HOTSPOT_SENDING = 0x04
CMD_OOK_RX = 0x72
CMD_NET = 0x5C      # core/hostlink_net.h
NET_OPEN, NET_STATUS, NET_READ, NET_WRITE, NET_CLOSE, NET_ADDRESSES = range(6)
NET_CAN_WRITE, NET_UNREAD, NET_LIMITED = 1, 2, 4
NET_STATES = ("idle", "looking up the name", "connecting", "open", "closed",
              "failed")
NET_PIECE = 200     # Bytes of a write
NET_POLL_S = 0.1
CMD_STACKS = 0x0B
STACK_ENTRY = struct.Struct("<8sII")
CMD_SET_RSSI_CAL = 0x0C
CMD_SET_SQUELCH = 0x0D
CMD_SEND_SMS = 0x10
CMD_SEND_DMR_DATA = 0x11
CMD_SEND_DMR_BURSTS = 0x12
CMD_KEY = 0x20
CMD_SCREEN = 0x21
CMD_PTT = 0x22
CMD_SET_BANDWIDTH = 0x5B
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
CMD_SCAN = 0x60
CMD_DUAL_WATCH = 0x61
CMD_SCOPE = 0x62
CMD_FOX_HUNT = 0x63
CMD_SSTV = 0x64
SSTV_OP_STATUS = 0x00
SSTV_OP_ROW = 0x01
SSTV_OP_GET_SETTINGS = 0x02
SSTV_OP_SET_SETTINGS = 0x03
SSTV_OP_SAVE_STATUS = 0x04
SSTV_OP_SEND = 0x05
SSTV_TX_PATH = "/msg/sstv_tx.bmp"
SSTV_SAVE_MODES = ["off", "on", "full"]
SSTV_KEEPS = [5, 10, 20, 50, 100]
SSTV_DIR = "/sstv"
SSTV_STATUS = struct.Struct("<BBHHH8s")
SSTV_SHOWN = 0x01
SSTV_RECEIVING = 0x02
SSTV_SUPPORTED = 0x04
SSTV_START = 0x00
SSTV_END = 0x01
CMD_C6000 = 0x65
CMD_LOG = 0x66
LOG_OPS = {"info": 0, "read": 1, "heard": 2, "clear": 3, "enable": 4,
           "events": 5}
LOG_READ_MAX = 15
# struct eventRecord, core/eventlog.h: 32 bytes
LOG_RECORD = struct.Struct("<IIHBBbB9s9s")
LOG_CONVERTER = 0x80000000  # EVENTLOG_CONVERTER, in the frequency
ROLL_PATH = "/nets/current.csv"  # ROLL_FILE, core/roll_call.h
LOG_KINDS = {1: "TX", 2: "RX", 3: "MSG", 4: "CRASH"}
CMD_SHIFT = 0x67
CMD_CONFIG = 0x69
CONFIG_RELOAD = 0x00
CONFIG_EXPORT = 0x01
CONFIG_IMPORT = 0x02
CODEPLUG_TIMEOUT_S = 300  # A large codeplug, read or written whole
CONFIG_SAVE = 0x03
CONFIG_SAVE_TIMEOUT_S = 5
CONFIG_TX_WAIT_S = 60.0  # For the end of a transmission
CONFIG_TX_POLL_S = 0.5
CONFIG_SET = 0x04
CONFIG_PROFILE_SAVE = 0x05
CONFIG_PROFILE_LOAD = 0x06
CONFIG_PROFILE_DIFF = 0x07
PROFILE_ALL = 0x01  # Flag of a load
ZONE_PLACE_PATH = "/config/zone_places.csv"
ZONE_PLACE_COLUMNS = ["zone", "lat", "lon", "radius_km"]
ZONE_RADIUS_KM = (0.1, 999.0)
SHORTCUT_PATH = "/config/shortcuts.txt"
SHORTCUT_KINDS = ("menu", "setting", "action", "script", "profile")
SHORTCUT_TARGET_MAX = 31
PROFILE_DIR = "/config/profiles"
PROFILE_EXT = ".ini"
CONFIG_CSV_FILES = {"contacts": 0x01, "channels": 0x02, "zones": 0x04}
CONFIG_SETTINGS_PATH = "/config/settings.ini"
CMD_RECORDER = 0x6A
REC_STATUS = 0x00
REC_RECORD = 0x01
REC_STOP = 0x02
REC_PLAY = 0x03
REC_PAUSE = 0x04
REC_SEND = 0x05
REC_DIR = "/rec"
REC_STATES = {0: "idle", 1: "recording", 2: "playing", 3: "sending"}
REC_FLAGS = {0x01: "manual", 0x02: "memo", 0x04: "auto", 0x08: "full",
             0x10: "file open", 0x20: "paused"}
CMD_M17 = 0x68
M17_OPS = {"status": 0, "bert": 1, "bert-clear": 2, "command": 3, "dest": 4,
           "settings": 5}
M17_STATUS = struct.Struct("<BBIIII10s10sBBB")
M17_BERT_MODES = ("off", "rx", "tx")
M17_COMMANDS = ("link", "unlink", "info", "echo")
M17_WHEN = ("ptt", "now", "setting")
M17_CMD_LENGTHS_MS = (240, 480, 1000)
M17_BUSY_WAITS_S = (0, 2, 5, 10)
SHIFT_GET = 0x00
SHIFT_SET = 0x01
SHIFT_SETTINGS = 0x02
SHIFT_TX_STATUS = 0x03
SHIFT_DIRECTIONS = ("simplex", "plus", "minus")
C6000_STATUS = 0x00
C6000_GET_DEVIATION = 0x01
C6000_SET_DEVIATION = 0x02
C6000_GET_OPTIONS = 0x03
C6000_SET_OPTIONS = 0x04
C6000_STATUS_ENTRY = struct.Struct("<BBIIIIII")
C6000_DEVIATION = struct.Struct("<HHBBB")
# HOSTLINK_C6000_GET_OPTIONS, after the byte saying if the path is selectable
C6000_OPTIONS = ("chip_path", "rx_invert_vhf", "rx_invert_uhf", "tx_invert",
                 "rx_gain", "idle", "dibits", "timeout")
C6000_CHOICES = {
    "idle": ("alternate", "plus1", "minus1", "outer"),
    "dibits": ("etsi", "binary", "gray", "swapped"),
    "timeout": ("200ms", "100ms", "400ms", "800ms"),
}

EVT_MESSAGE = 0x40
EVT_DMR_DATA = 0x41
EVT_DMR_TX_DONE = 0x42
EVT_SPY = 0x43
EVT_SCREEN = 0x44
EVT_AUDIO = 0x45
EVT_SCAN = 0x46
EVT_SCOPE = 0x47
EVT_FOX_HUNT = 0x48
EVT_SSTV = 0x49
EVT_LOG = 0x4A
EVT_DUAL_WATCH = 0x4B
EVT_C6000 = 0x4C
EVT_RECORDER = 0x4D
EVT_KISS = 0x4E
EVT_HOTSPOT = 0x4F

EVENTS_MESSAGES = 0x01
EVENTS_DMR_DATA = 0x02
EVENTS_SPY = 0x04
EVENTS_SCREEN = 0x08
EVENTS_AUDIO = 0x10
EVENTS_SCAN = 0x20
EVENTS_DUAL_WATCH = 0x40
EVENTS_C6000 = 0x80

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
# enum hostlinkDataFlag
DATA_GROUP = 0x01
DATA_CONFIRMED = 0x02
DATA_RATES = {"1/2": 0x00, "3/4": 0x04, "1": 0x08}
DATA_RATE_MASK = 0x0C
DMR_BLOCK_BYTES = 12
MAX_BURSTS = 41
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
SCAN_LISTS = "/cps/scanlists.bin"  # core/scan_list.h
SCAN_LIST_MAX = 32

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
TRANSPORT_SELCALL = 15
TRANSPORT_MESH = 13
MESH_TEXT_MAX = 32          # MESH_WRAP_TEXT_MAX of core/mesh.h
MESH_BROADCAST = 0xFFFFFF
MESH_CALL_MAX = 9           # A callsign the radio looks up
LOOKUP_TIMEOUT = 15.0       # Reading a large user database, s
TRANSPORT_POCSAG = 2
TRANSPORT_RTTY = 1
TRANSPORT_APRS = 3

# DMR message formats, as transports: enum sms_transport
DMR_FORMATS = {"tms": TRANSPORT_DMR, "standard": 9, "etsi": 10, "hytera": 11,
               "defined": 12}
DTMF_DIGITS = set("0123456789*#ABCDabcd")
DATA_HEADER = 6

# enum opmode, openrtx/include/rtx/rtx.h
MODES = {
    "fm": 1, "dmr": 2, "m17": 3, "rtty": 4, "pocsag": 5, "ook": 6,
    "aprs": 7, "cw": 8, "sstv": 9, "dmr2": 10, "ysf": 11,
    "sonde": 13, "nxdn": 14, "dstar": 15, "p25": 16,
}
MODE_NAMES = {v: k.upper() for k, v in MODES.items()}
MODE_NAMES[0] = "NONE"
MODE_NAMES[12] = "SCOPE"
MODE_NAMES[17] = "ALL"  # Searching for the mode received, setting rx_all

# Band scope and fox hunt, core/hostlink_scope.h and core/hostlink_foxhunt.h
SCOPE_OPS = {"get": 0, "start": 1, "stop": 2, "set": 3, "listen": 4,
             "read": 5, "events": 6}
SCOPE_STEPS_HZ = (5000, 6250, 10000, 12500, 25000, 50000, 100000)
SCOPE_BINS = (32, 64, 128)
SCOPE_NO_LEVEL = -128
SCOPE_GET_FORMAT = "<BBIIBBBIB"
SCOPE_GET_FIELDS = ("active", "listen", "center", "freq", "step_index",
                    "bins_index", "waterfall", "step_hz", "bins")
SCOPE_SWEEP_FORMAT = "<IIIB"
SCOPE_WRAP_FORMAT = "<BBi"
# Variants, after the fields above, in firmware that has them
SCOPE_VARIANT_FORMAT = "<BBHBBBBbH"
SCOPE_VARIANT_FIELDS = ("wrap", "settle_index", "settle_us", "keep_first",
                        "decay_index", "decay_db", "range_index", "top_dbm",
                        "event_ms")
SCOPE_SETTLE_US = (500, 250, 1000, 2000)
SCOPE_DECAYS = ("1", "2", "4", "hold")
SCOPE_TOPS = (-47, -37, -57, -67)
FOX_OPS = {"get": 0, "start": 1, "stop": 2, "reset": 3, "set": 4,
           "events": 5}
FOX_PITCHES = ("400-1600", "600-2400", "300-3000")
FOX_GET_FORMAT = "<BBBhbHHHBhBiiIH"
FOX_GET_FIELDS = ("active", "beep", "pitch_index", "level", "squelch",
                  "pitch", "low", "high", "has_max", "max", "has_max_pos",
                  "max_lat", "max_lon", "distance", "bearing")
FOX_VARIANT_FORMAT = "<BBBbBHH"
FOX_VARIANT_FIELDS = ("volume_index", "volume", "top_index", "top_dbm",
                      "period_index", "period_ms", "event_ms")
FOX_VOLUMES = ("speaker", "25", "50", "75", "100")
FOX_TOPS = (-40, -30, -50, -60)
FOX_PERIODS = (600, 300, 1000, 1500)
FOX_NO_DISTANCE = 0xFFFFFFFF
FOX_NO_BEARING = 0xFFFF

TRANSPORTS = {1: "RTTY", 2: "POCSAG", 3: "APRS", 4: "DMR", 5: "CW", 6: "HELL",
              7: "DTMF", 8: "M17", 9: "DMR Standard", 10: "DMR ETSI",
              11: "DMR Hytera", 12: "DMR Defined", 13: "Mesh", 14: "Warning", 15: "5-tone",
              16: "DSC", 17: "Beacon", 18: "FLEX"}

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
# The radio itself while it is a USB network card, core/netcard.h
RADIO_ADDRESS = "10.184.255.1"
CABLE_ADDRESSES = (RADIO_ADDRESS, "12.255.255.1", "127.0.0.1")
HOSTLINK_UDP_PORT = 4007

# enum hostlinkStatus: Linux errno numbers, whatever the PC runs
STATUS_NAMES = {
    1: "not allowed now: TX is disabled (a receive only channel?), or not in the right mode (EPERM)",
    2: "no such file or NVM area (ENOENT)",
    5: "error (EIO)",
    9: "file not open for that (EBADF)",
    11: "try again (EAGAIN)",
    12: "out of memory (ENOMEM)",
    13: "refused by the other radio (EACCES)",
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
    74: "broken data (EBADMSG)",
    89: "no DNS server set (EDESTADDRREQ)",
    90: "text or file too long (EMSGSIZE)",
    95: "not supported (ENOTSUP)",
    99: "no DMR ID set (EADDRNOTAVAIL)",
    100: "no network (ENETDOWN)",
    104: "the other end broke it off (ECONNRESET)",
    107: "no connection open (ENOTCONN)",
    110: "repeater or radio did not answer (ETIMEDOUT)",
    111: "the other end refused (ECONNREFUSED)",
    113: "no way to that address (EHOSTUNREACH)",
    125: "canceled (ECANCELED)",
}
ENOENT = 2
EACCES = 13
EBUSY = 16
EEXIST = 17
ENODEV = 19
EINVAL = 22
ENOTSUP = 95
EPERM = 1


def status_text(status: int) -> str:
    return STATUS_NAMES.get(-status, f"error {status}")


class LinkError(RuntimeError):
    def __init__(self, message: str, status: int = 0,
                 data: bytes = b"") -> None:
        super().__init__(message)
        self.status = status
        self.data = data    # Payload that came with the status


# -- Framing ----------------------------------------------------------------

SLIP_END = 0xC0
SLIP_ESC = 0xDB
SLIP_ESC_END = 0xDC
SLIP_ESC_ESC = 0xDD


def crc16(data: bytes) -> int:
    """CRC-16/XMODEM, as crc_ccitt() of openrtx/src/core/crc.c: the CCITT
    polynomial from 0, which binascii computes in C."""
    return binascii.crc_hqx(data, 0)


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
    """Frames between END bytes. A whole frame is unescaped at once: a byte
    loop in Python would cost seconds per megabyte of a backup."""

    ESCAPED = re.compile(rb"\xdb(.)?", re.DOTALL)

    def __init__(self) -> None:
        self.buf = bytearray()

    @staticmethod
    def _unescape(match: re.Match) -> bytes:
        byte = match.group(1)
        if byte is None:        # ESC just before END
            return b""
        return {b"\xdc": b"\xc0", b"\xdd": b"\xdb"}.get(byte, byte)

    def feed(self, data: bytes) -> list[bytes]:
        frames = []
        chunks = data.split(bytes([SLIP_END]))
        self.buf += chunks[0]
        for chunk in chunks[1:]:
            frame = self.ESCAPED.sub(self._unescape, bytes(self.buf))
            if frame:
                frames.append(frame)
            self.buf[:] = chunk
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
        """What has arrived, waiting up to 50 ms for the first byte."""
        if self.serial is not None:
            # read(n) waits for all n bytes: only ask for those already in
            data = self.serial.read(1)
            waiting = self.serial.in_waiting
            return data + self.serial.read(waiting) if waiting else data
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


def network_password() -> Optional[str]:
    """The network password: from the environment, a file or a prompt, never
    from the command line, which other users of the PC can read."""
    if "OPENRTX_PASSWORD" in os.environ:
        return os.environ["OPENRTX_PASSWORD"]
    if "OPENRTX_PASSWORD_FILE" in os.environ:
        path = os.environ["OPENRTX_PASSWORD_FILE"]
        try:
            return Path(path).read_text(encoding="utf-8").splitlines()[0]
        except (OSError, IndexError) as err:
            raise LinkError(f"OPENRTX_PASSWORD_FILE: {err}") from None
    if sys.stdin is not None and sys.stdin.isatty():
        return getpass.getpass("Network password of the radio: ")
    return None


class UdpPort:
    """The host link of a radio in USB Network mode: the bytes of the serial
    port, in datagrams small enough for its MTU of 500, of a session that
    proves the network password (docs/specs/net-services.md, Security)."""

    CHUNK = 400
    LOGIN_TIMEOUT_S = 1.0
    KEEPALIVE_S = 60
    # Another radio, through that of this PC: some 200 bytes a second. The
    # session is not kept: that would transmit
    AIR_TIMEOUT_S = 25.0
    HELLO, CHALLENGE, LOGIN, WELCOME, DATA, NO_SESSION = (
        b"RL" + bytes([n]) for n in range(1, 7))

    def __init__(self, host: str, password=None) -> None:
        """password: a function that gives it, instead of asking for it."""
        self.password = password or network_password
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.connect((host or RADIO_ADDRESS, HOSTLINK_UDP_PORT))
        # Not the end of a cable, or an own address, which may be either
        self.by_radio = bool(host) and host not in CABLE_ADDRESSES
        if self.by_radio:
            self.LOGIN_TIMEOUT_S = self.AIR_TIMEOUT_S
        self.key: Optional[bytes] = None  # None: no session
        self.refusal: Optional[str] = None  # Why commands are refused
        self.sent = self.received = 0
        self.last_sent = time.monotonic()
        self.lock = threading.Lock()
        try:
            self.login()
        except BaseException:
            self.socket.close()
            raise
        self.socket.settimeout(0.05)

    def request(self, message: bytes, kinds: tuple, nonce: bytes) -> bytes:
        """Send until one of these answers to the nonce comes."""
        for _ in range(3):
            self.socket.send(message)
            deadline = time.monotonic() + self.LOGIN_TIMEOUT_S
            while (left := deadline - time.monotonic()) > 0:
                self.socket.settimeout(left)
                try:
                    answer = self.socket.recv(2048)
                except (TimeoutError, ConnectionRefusedError):
                    break
                if answer == self.NO_SESSION and answer in kinds:
                    return answer
                if answer[:3] in kinds and answer[4:20] == nonce:
                    return answer
        return b""

    def login(self) -> None:
        for _ in range(2):
            nonce = os.urandom(16)
            answer = self.request(self.HELLO + nonce, (self.CHALLENGE,), nonce)
            if len(answer) != 36:
                return  # Older firmware takes the bare frames, or no radio
            if answer[3] == 0:
                self.refusal = ("no network password is set on the radio: "
                                "without one the network only gets the ping. "
                                "Set it on the radio, USB Network > Password, "
                                "or in settings.ini over the serial port")
                return
            password = self.password()
            if not password:
                raise LinkError("the radio asks for the network password: set "
                                "OPENRTX_PASSWORD or OPENRTX_PASSWORD_FILE")
            key = hmac.digest(password.encode(), b"OpenRTX host link"
                              + answer[4:], "sha256")
            answer = self.request(
                self.LOGIN + answer[4:]
                + hmac.digest(key, b"login", "sha256")[:16],
                (self.WELCOME, self.NO_SESSION), nonce)
            if answer != self.NO_SESSION:  # Else the prompt took too long
                self.welcome(key, answer)
                return
        raise LinkError("the radio did not take the login")

    def welcome(self, key: bytes, answer: bytes) -> None:
        if not answer:
            raise LinkError("the radio did not answer the login")
        if answer[3] == 1:
            raise LinkError("wrong network password")
        if answer[3] == 2:
            raise LinkError("too many wrong passwords: try again in "
                            f"{answer[20]} s")
        proof = hmac.digest(key, b"welcome", "sha256")[:16]
        if not hmac.compare_digest(answer[20:], proof):
            raise LinkError("this is not the radio: it does not know the "
                            "password")
        self.key = key

    def mac(self, direction: int, counter: bytes, data: bytes) -> bytes:
        assert self.key is not None
        return hmac.digest(self.key, bytes([direction]) + counter + data,
                           "sha256")[:12]

    def send(self, data: bytes) -> None:
        with self.lock:
            if self.key is not None:
                self.sent += 1
                counter = struct.pack("<I", self.sent)
                data = self.DATA + counter + self.mac(0, counter, data) + data
            self.last_sent = time.monotonic()
            self.socket.send(data)

    def read(self) -> bytes:
        if self.key is not None and not self.by_radio and \
                time.monotonic() - self.last_sent > self.KEEPALIVE_S:
            self.send(b"")
        try:
            data = self.socket.recv(2048)
        except (TimeoutError, ConnectionRefusedError):
            return b""
        if self.key is None:
            return b"" if data[:2] == b"RL" else data
        if data == self.NO_SESSION:
            raise OSError("the session with the radio ended: another program "
                          "logged in, or the password changed")
        counter, payload = data[3:7], data[19:]
        if data[:3] != self.DATA or len(data) < 19 or \
                not hmac.compare_digest(data[7:19],
                                        self.mac(1, counter, payload)):
            return b""
        number = struct.unpack("<I", counter)[0]
        if number <= self.received:
            return b""
        self.received = number
        return payload

    def write(self, data: bytes) -> None:
        for start in range(0, len(data), self.CHUNK):
            self.send(data[start:start + self.CHUNK])

    def close(self) -> None:
        self.socket.close()


def open_port(path: str):
    """A serial port, or "udp" or "udp:address"."""
    if is_udp_port(path):
        return UdpPort(path[4:])
    try:
        return Port(path)
    except OSError as err:
        raise LinkError(f"no radio at {path}: {err.strerror or err}. In USB "
                        "Network mode use -p udp") from err


def parse_ping(data: bytes) -> tuple[int, int, bytes]:
    """Version, longest command and name: 10 bytes, 16 of newer firmware."""
    version, maxlen = struct.unpack_from("<BH", data)
    return version, maxlen, data[3:]


def default_port(by_id: str = "/dev/serial/by-id") -> str:
    """The emulator when it runs, else the radio by its name on USB, as the
    number of its port changes, else the first serial port."""
    if os.path.exists(DEFAULT_PORTS[0]):
        return DEFAULT_PORTS[0]
    named = sorted(Path(by_id).glob("usb-OpenRTX_*"))
    return str(named[0]) if named else DEFAULT_PORTS[-1]


# -- Link -----------------------------------------------------------------------

@dataclass
class Event:
    type: int
    payload: bytes


class Link:
    """Commands and responses, events to a queue, on a reader thread."""

    TIMEOUT_S = 0.5
    RETRIES = 3
    PIPELINE_MAX = 16
    PIPELINE_BYTES = 768

    def __init__(self, path: str,
                 log: Optional[Callable[[bytes], None]] = None) -> None:
        self.port = open_port(path)
        self.by_radio = getattr(self.port, "by_radio", False)
        if self.by_radio:
            self.PIPELINE_MAX = 1
        self.log = log
        self.events: queue.Queue[Event] = queue.Queue()
        self.responses: queue.Queue[tuple[int, int, bytes]] = queue.Queue()
        self.tx_done: queue.Queue[int] = queue.Queue()
        self.lock = threading.Lock()
        # Not from 0: a late answer to a program that gave up would be taken
        self.seq = random.randrange(255)
        self.lost = ""  # Why the port is gone
        self.running = True
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def reason(self, status: int) -> str:
        """Text of a status, or why the network gets no more than that."""
        if (status == -EACCES) and isinstance(self.port, UdpPort):
            return self.port.refusal or ("not over this network: use the "
                                         "serial port (EACCES)")
        return status_text(status)

    def _read(self) -> None:
        decoder = SlipDecoder()
        while self.running:
            try:
                data = self.port.read()
            except OSError as err:
                self.lost = str(err)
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
                timeout: float = TIMEOUT_S, once: bool = False) -> bytes:
        """Send a command; return the response payload after the status.
        One that must not run twice is sent once only."""
        if self.by_radio:
            timeout = max(timeout, UdpPort.AIR_TIMEOUT_S)
        with self.lock:
            for _ in range(1 if once else self.RETRIES):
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
                            raise LinkError(self.reason(status), status,
                                            rdata[1:])
                        return rdata[1:]
        raise LinkError(self.lost or "no response from the radio")

    def pipeline(self, cmd: int, payloads: list[bytes],
                 timeout: float = TIMEOUT_S) -> list[bytes]:
        """Send the commands with several in flight; return their response
        payloads, in order.

        The radio takes commands from its USB buffer one after the other and
        answers each in turn, so a few may wait there together: up to
        PIPELINE_MAX, of PIPELINE_BYTES encoded at most (it holds 1024).
        Only for commands that may run twice: when a response is missing for
        timeout, the commands still unanswered are sent again.
        """
        if self.by_radio:
            timeout = max(timeout, UdpPort.AIR_TIMEOUT_S)
        results: list[Optional[bytes]] = [None] * len(payloads)
        pending: dict[int, tuple[int, int]] = {}  # seq: index, bytes
        todo = list(reversed(range(len(payloads))))  # The next one last
        in_flight = retries = 0
        with self.lock:
            while todo or pending:
                while todo and (len(pending) < self.PIPELINE_MAX):
                    seq = (self.seq % 255) + 1
                    encoded = slip_encode(build_frame(cmd, seq,
                                                      payloads[todo[-1]]))
                    if pending and (in_flight + len(encoded)
                                    > self.PIPELINE_BYTES):
                        break
                    self.seq = seq
                    self.port.write(encoded)
                    pending[seq] = (todo.pop(), len(encoded))
                    in_flight += len(encoded)
                try:
                    rtype, rseq, rdata = self.responses.get(timeout=timeout)
                except queue.Empty:
                    retries += 1
                    if retries >= self.RETRIES:
                        raise LinkError("no response from the radio")
                    todo += sorted((i for i, _ in pending.values()),
                                   reverse=True)
                    pending.clear()
                    in_flight = 0
                    continue
                if (rtype != cmd | RESPONSE) or (rseq not in pending):
                    continue
                status = struct.unpack("b", rdata[:1])[0]
                if status < 0:
                    raise LinkError(self.reason(status), status)
                index, size = pending.pop(rseq)
                in_flight -= size
                results[index] = rdata[1:]
                retries = 0
        return results  # type: ignore[return-value]

    def set_events(self, mask: int) -> None:
        self.command(CMD_SET_EVENTS, bytes([mask]))

    def close(self) -> None:
        try:
            if not self.by_radio:  # It has no events there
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
                      group: bool = False, timeout: float = 60,
                      confirmed: bool = False,
                      rate: Optional[str] = None) -> None:
        """Send a DMR data packet and wait until it is on air, or a confirmed
        one until the other radio has it."""
        self.drain_tx_done()
        flags = data_flags(group, confirmed, rate)
        self.command(CMD_SEND_DMR_DATA,
                     struct.pack("<IBB", dst, sap, flags) + data)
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


def data_flags(group: bool, confirmed: bool, rate: Optional[str]) -> int:
    """Flags of a data packet to send. Without a rate, the one commercial
    radios use: 3/4 for confirmed data, 1/2 for the rest."""
    if rate is None:
        rate = "3/4" if confirmed else "1/2"
    return (DATA_GROUP if group else 0) \
        | (DATA_CONFIRMED if confirmed else 0) | DATA_RATES[rate]


def data_flags_text(flags: int) -> str:
    rates = {value: name for name, value in DATA_RATES.items()}
    text = f"rate {rates.get(flags & DATA_RATE_MASK, '?')}"
    return text + (", confirmed" if flags & DATA_CONFIRMED else "")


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
# Appended by radios with a converter offset, core/converter.h
STATUS_CONVERTER_FORMAT = "<i"
CONVERTER_UNIT_HZ = 100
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
    converter = payload[size + struct.calcsize(STATUS_RSSI_FORMAT):][:4]
    # Hz, what the radio shows above rx and tx; 0 without a converter
    st["converter"] = 0
    if len(converter) == struct.calcsize(STATUS_CONVERTER_FORMAT):
        st["converter"] = CONVERTER_UNIT_HZ * struct.unpack(
            STATUS_CONVERTER_FORMAT, converter)[0]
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


def parse_with_variants(payload: bytes, fmt: str, fields: tuple,
                        vfmt: str, vfields: tuple) -> dict:
    """A GET response: the common fields, and the variants when the firmware
    sends them."""
    size = struct.calcsize(fmt)
    st = dict(zip(fields, struct.unpack(fmt, payload[:size])))
    extra = payload[size:size + struct.calcsize(vfmt)]
    if len(extra) == struct.calcsize(vfmt):
        st.update(zip(vfields, struct.unpack(vfmt, extra)))
    return st


def parse_scope_state(payload: bytes) -> dict:
    """SCOPE GET response."""
    return parse_with_variants(payload, SCOPE_GET_FORMAT, SCOPE_GET_FIELDS,
                               SCOPE_VARIANT_FORMAT, SCOPE_VARIANT_FIELDS)


def parse_sweep(payload: bytes) -> dict:
    """SCOPE READ response and SCOPE event: the levels in dBm, None where
    the frequency is outside the radio's bands, and the frequency of each
    bin, wrapped on to the other band where the sweep wraps."""
    size = struct.calcsize(SCOPE_SWEEP_FORMAT)
    seq, first, step, bins = struct.unpack(SCOPE_SWEEP_FORMAT,
                                           payload[:size])
    levels = struct.unpack(f"<{bins}b", payload[size:size + bins])
    wrap_bin, below, wrap_hz = 0, 0, 0
    wrap_size = struct.calcsize(SCOPE_WRAP_FORMAT)
    tail = payload[size + bins:size + bins + wrap_size]
    if len(tail) == wrap_size:
        wrap_bin, below, wrap_hz = struct.unpack(SCOPE_WRAP_FORMAT, tail)
    freqs = []
    for i in range(bins):
        freq = first + i * step
        if wrap_hz and ((i >= wrap_bin) != bool(below)):
            freq += wrap_hz
        freqs.append(freq)
    return {"seq": seq, "first": first, "step": step, "freqs": freqs,
            "levels": [None if v == SCOPE_NO_LEVEL else v for v in levels]}


def parse_fox_state(payload: bytes) -> dict:
    """FOX_HUNT GET response and FOX_HUNT event."""
    st = parse_with_variants(payload, FOX_GET_FORMAT, FOX_GET_FIELDS,
                             FOX_VARIANT_FORMAT, FOX_VARIANT_FIELDS)
    if st["distance"] == FOX_NO_DISTANCE:
        st["distance"] = None
    if st["bearing"] == FOX_NO_BEARING:
        st["bearing"] = None
    return st


def sweep_text(sweep: dict) -> str:
    """A sweep as one line per bin: frequency, level, a bar."""
    lines = [f"sweep {sweep['seq']}, step {sweep['step'] / 1e3:g} kHz"]
    for freq, level in zip(sweep["freqs"], sweep["levels"]):
        freq /= 1e6
        if level is None:
            lines.append(f"{freq:11.5f}  ---")
        else:
            bar = "#" * max(0, (level + 127) // 2)
            lines.append(f"{freq:11.5f} {level:4d} {bar}")
    return "\n".join(lines)


def fox_text(st: dict) -> str:
    lines = [f"fox hunt {'open' if st['active'] else 'closed'}",
             f"level    {st['level']} dBm (squelch {st['squelch']} dBm), "
             f"pitch {st['pitch']} Hz",
             f"beep     {'on' if st['beep'] else 'off'}, "
             f"{st['low']}-{st['high']} Hz"]
    if st["has_max"]:
        lines.append(f"maximum  {st['max']} dBm")
        if st["has_max_pos"]:
            lines.append(f"         at {st['max_lat'] / 1e6:.6f} "
                         f"{st['max_lon'] / 1e6:.6f}")
        if st["distance"] is not None:
            lines.append(f"         {st['distance']} m away, bearing "
                         f"{st['bearing']} deg")
    else:
        lines.append("maximum  none yet")
    if "volume" in st:
        volume = f"{st['volume']} %" if st["volume"] else "speaker volume"
        lines.append(f"beep     {volume}, every {st['period_ms']} ms, "
                     f"top pitch at {st['top_dbm']} dBm")
    return "\n".join(lines)


def mhz(value: str) -> int:
    return int(round(float(value) * 1e6))


def cmd_ping(link: Link, args) -> None:
    version, maxlen, name = parse_ping(link.command(CMD_PING))
    name = name.rstrip(b"\0").decode()
    print(f"{name}: host link v{version}, "
          f"commands up to {maxlen} bytes")


def cmd_status(link: Link, args) -> None:
    st = link.status()
    op = {0: "off", 1: "RX", 2: "TX"}.get(st["op"], "?")
    print(f"mode     {MODE_NAMES.get(st['mode'], st['mode'])} ({op})")
    print(f"RX       {st['rx'] / 1e6:.5f} MHz")
    print(f"TX       {st['tx'] / 1e6:.5f} MHz")
    if st["converter"]:
        print(f"shown    {(st['rx'] + st['converter']) / 1e6:.5f} MHz, "
              f"converter {st['converter'] / 1e6:+.4f} MHz")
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


def cmd_bandwidth(link: Link, args) -> None:
    link.command(CMD_SET_BANDWIDTH, bytes([0 if args.khz == "12.5" else 1]))


def cmd_ptt(link: Link, args) -> None:
    """Hold the PC's PTT for some seconds, kept alive, released at the end
    or on Ctrl-C; the radio lets go by itself if the link stops."""
    end = time.monotonic() + args.seconds
    link.command(CMD_PTT, b"\x01")
    try:
        while time.monotonic() < end:
            time.sleep(min(PTT_KEEPALIVE_S, max(end - time.monotonic(), 0)))
            if time.monotonic() < end:
                link.command(CMD_PTT, b"\x01")
    finally:
        link.command(CMD_PTT, b"\x00")


def cmd_mode(link: Link, args) -> None:
    link.command(CMD_SET_MODE, bytes([MODES[args.mode]]))


def cmd_dmr(link: Link, args) -> None:
    link.command(CMD_SET_DMR, bytes([args.cc, args.ts]))


def cmd_dmr_call(link: Link, args) -> None:
    """Whom PTT calls on the channel in use."""
    if args.id is None:
        kind = 0
    else:
        kind = 2 if args.private else 1
    link.command(CMD_SET_DMR, struct.pack("<BI", kind, args.id or 0))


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
    """CW, Hellschreiber, DTMF or 5-tone, sent by the radio's CW mode."""
    transport = {"cw": TRANSPORT_CW, "hell": TRANSPORT_HELL,
                 "dtmf": TRANSPORT_DTMF,
                 "selcall": TRANSPORT_SELCALL}[args.command]
    if transport == TRANSPORT_DTMF and not set(args.text) <= DTMF_DIGITS:
        raise LinkError("DTMF digits are 0-9, *, # and A-D")
    if transport == TRANSPORT_SELCALL and not (
            len(args.text) == 5 and set(args.text) <= set("0123456789")):
        raise LinkError("a 5-tone ID has 5 digits")
    text = args.text.encode("ascii", errors="replace")
    link.command(CMD_SEND_SMS, struct.pack("<BI", transport, 0) + text)


def cmd_rtty(link: Link, args) -> None:
    """RTTY SMS to a 24-bit station ID, sent by the radio's RTTY mode."""
    if not 0 <= args.id <= 0xFFFFFF:
        raise LinkError("an RTTY station ID is 0 to 16777215")
    text = args.text.upper().encode("ascii", errors="replace")
    if len(text) > 20:
        raise LinkError("an RTTY message is up to 20 characters")
    link.command(CMD_SEND_SMS, struct.pack("<BI", TRANSPORT_RTTY, args.id)
                 + text)


def cmd_aprs(link: Link, args) -> None:
    """APRS message to an addressee, sent by the radio's APRS mode."""
    call = args.addressee.upper().encode("ascii")
    if not 1 <= len(call) <= 9:
        raise LinkError("an APRS addressee is 1 to 9 characters")
    text = args.text.encode("ascii", errors="replace")
    if not 1 <= len(text) <= 67:
        raise LinkError("an APRS message is 1 to 67 characters")
    link.command(CMD_SEND_SMS, struct.pack("<BI", TRANSPORT_APRS, 0) + call
                 + b"\0" + text)


def cmd_pocsag(link: Link, args) -> None:
    """POCSAG page, sent by the radio's POCSAG mode at its baud rate."""
    if not 0 <= args.ric <= 0x1FFFFF:
        raise LinkError("a RIC is 0 to 2097151")
    text = args.text.encode("ascii", errors="replace")
    if len(text) > 40:
        raise LinkError("a page is up to 40 characters")
    link.command(CMD_SEND_SMS, struct.pack("<BI", TRANSPORT_POCSAG, args.ric)
                 + text)


def cmd_mesh(link: Link, args) -> None:
    """Mesh message to a station ID or callsign, by the radio's M17 mode."""
    number = int(args.id) if args.id.isdecimal() else 0
    if args.id.isdecimal() and not 1 <= number <= MESH_BROADCAST:
        raise LinkError("a mesh station ID is 1 to 16777215")
    call = b"" if number else args.id.upper().encode("ascii", "replace")
    if not number and not 1 <= len(call) <= MESH_CALL_MAX:
        raise LinkError(f"a callsign is 1 to {MESH_CALL_MAX} characters")
    text = args.text.encode("ascii", errors="replace")
    if not 1 <= len(text) <= MESH_TEXT_MAX:
        raise LinkError(f"a mesh message is 1 to {MESH_TEXT_MAX} characters")
    if call:
        text = call + b"\0" + text
    try:
        link.command(CMD_SEND_SMS, struct.pack("<BI", TRANSPORT_MESH, number)
                     + text, timeout=LOOKUP_TIMEOUT if call else Link.TIMEOUT_S)
    except LinkError as error:
        if call and error.status == ENOENT:
            raise LinkError(f"no contact and no user {args.id.upper()}: use "
                            "the DMR ID", ENOENT) from error
        if call and error.status == EEXIST:
            raise LinkError(f"{args.id.upper()} has several DMR IDs: use one "
                            "of them", EEXIST) from error
        raise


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


def add_data_options(p) -> None:
    p.add_argument("--confirmed", action="store_true",
                   help="the other radio answers, and the packet is sent "
                   "again until it has it (its setting dmr_data_ack)")
    p.add_argument("--rate", choices=list(DATA_RATES),
                   help="rate of the blocks: 3/4 for confirmed data, else "
                   "1/2; 1 has no error correction")


def cmd_send_data(link: Link, args) -> None:
    data = read_payload(args)
    if not 0 < len(data) <= DMR_DATA_MTU:
        raise LinkError(f"packets are 1 to {DMR_DATA_MTU} bytes")
    if args.group and args.confirmed:
        raise LinkError("a talkgroup cannot confirm a packet")
    link.send_dmr_data(args.dst, data, args.sap, args.group,
                       confirmed=args.confirmed, rate=args.rate)
    print(f"{'delivered' if args.confirmed else 'sent'} {len(data)} bytes")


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
    # The channel of the list, in firmware that has one
    listed = struct.unpack("<H", payload[22:24])[0] if len(payload) >= 24 else 0
    return {"side": "AB"[side & 1], "on": bool(on),
            "mode": "stay" if mode else "switch", "away": bool(away),
            "last": DUAL_EVENTS.get(last, last), "count": count,
            "quiet_ms": quiet, "interval_ms": interval, "other_mem": bool(mem),
            "other_index": index, "other_rx": rx, "other_tx": tx,
            "other_mode": MODE_NAMES.get(opmode, opmode), "listed": listed}


def format_dual_status(st: dict) -> str:
    other = "AB"[st["side"] == "A"]
    where = (f"channel {st['other_index'] + 1}" if st["other_mem"]
             else "VFO")
    receiving = ""
    if st["away"]:
        receiving = (f", receiving channel {st['listed']} of the list"
                     if st["listed"] else ", receiving there")
    elif st["listed"]:
        receiving = f", heard last: channel {st['listed']} of the list"
    return (f"side {st['side']} shown; dual watch "
            f"{'on' if st['on'] else 'off'}, {st['mode']}, quiet "
            f"{st['quiet_ms'] / 1000:g} s, interval "
            f"{st['interval_ms'] / 1000:g} s; {other}: {where} "
            f"{st['other_rx'] / 1e6:.5f} MHz {st['other_mode']}"
            f"{receiving}; last change "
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
              f"{data_flags_text(event.payload[9])}, "
              f"{len(data)} bytes: {data[:32].hex()}"
              f"{'...' if len(data) > 32 else ''}")
    elif event.type == EVT_SSTV:
        kind = "start" if event.payload[0] == SSTV_START else "end"
        status = decode_sstv_status(event.payload[1:])
        print(f"{now} SSTV {kind}: {status.describe()}")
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
#     | 'RF' | type (1) | transfer (2) | chunk (2) | chunks (2) | crc16 (2)
#     | data |
# docs/specs/file-transfer.md. The CRC-16 (crc16()) covers the header before
# it and the data. Chunk 0 carries size (4), CRC-32 of the file (4) and the
# name; the receiver acks each chunk, the sender sends it again after
# ACK_TIMEOUT_S.

FILE_MAGIC = b"RF"
FILE_DATA = 0
FILE_ACK = 1
FILE_NAK = 2
FILE_ABORT = 0xFFFF
FILE_HEAD = struct.Struct("<2sBHHH")  # up to the CRC, which follows
FILE_HEADER_BYTES = FILE_HEAD.size + 2
FILE_CHUNK = 240
FILE_NAME_MAX = 40
FILE_SIZE_MAX = 65536
ACK_TIMEOUT_S = 10
FILE_RETRIES = 5


def file_packet(ftype: int, xfer: int, chunk: int, count: int,
                payload: bytes = b"") -> bytes:
    """A transfer packet: header, CRC-16 over it and the payload, payload."""
    head = FILE_HEAD.pack(FILE_MAGIC, ftype, xfer, chunk, count)
    return head + struct.pack("<H", crc16(head + payload)) + payload


def parse_file_packet(data: bytes):
    """(type, transfer, chunk, count, payload), or None if it is not a
    packet of a transfer or its CRC is wrong."""
    if len(data) < FILE_HEADER_BYTES:
        return None
    magic, ftype, xfer, chunk, count = FILE_HEAD.unpack(
        data[:FILE_HEAD.size])
    (crc,) = struct.unpack("<H", data[FILE_HEAD.size:FILE_HEADER_BYTES])
    payload = data[FILE_HEADER_BYTES:]
    if magic != FILE_MAGIC or crc != crc16(data[:FILE_HEAD.size] + payload):
        return None
    return ftype, xfer, chunk, count, payload


def clean_file_name(name: bytes) -> str:
    """Letters, digits and ._- stay, other bytes become _, a leading . too."""
    out = "".join(chr(b) if (chr(b).isascii() and (chr(b).isalnum()
                                                    or chr(b) in "._-"))
                  else "_" for b in name[:FILE_NAME_MAX])
    return ("_" + out[1:]) if out.startswith(".") else out


def file_chunk_count(size: int) -> int:
    return 1 + (size + FILE_CHUNK - 1) // FILE_CHUNK


def wait_file_answer(link: Link, peer: int, xfer: int, chunk: int):
    """FILE_ACK or FILE_NAK for the chunk (or the abort NAK), or None."""
    deadline = time.monotonic() + ACK_TIMEOUT_S
    while time.monotonic() < deadline:
        for event in next_events(link):
            if event.type != EVT_DMR_DATA:
                continue
            src, _dst, sap, _group, data = decode_data_event(event.payload)
            if (src != peer) or (sap != SAP_PROPRIETARY):
                continue
            pkt = parse_file_packet(data)
            if pkt is None or pkt[1] != xfer:
                continue
            if pkt[0] == FILE_NAK and pkt[2] == FILE_ABORT:
                raise LinkError("the receiver aborted the transfer")
            if pkt[0] in (FILE_ACK, FILE_NAK) and pkt[2] == chunk:
                return pkt[0]
    return None


def file_start_payload(name: str, body: bytes) -> bytes:
    return (struct.pack("<II", len(body), zlib.crc32(body))
            + name.encode("ascii", "replace")[:FILE_NAME_MAX])


def cmd_file_send(link: Link, args) -> None:
    path = Path(args.file)
    body = path.read_bytes()
    if len(body) > FILE_SIZE_MAX:
        raise LinkError(f"files are up to {FILE_SIZE_MAX} bytes")
    chunks = [file_start_payload(path.name, body)]
    chunks += [body[i:i + FILE_CHUNK] for i in range(0, len(body), FILE_CHUNK)]
    xfer = int(time.time()) & 0xFFFF
    link.set_events(EVENTS_DMR_DATA)

    for index, chunk in enumerate(chunks):
        packet = file_packet(FILE_DATA, xfer, index, len(chunks), chunk)
        for attempt in range(FILE_RETRIES + 1):
            link.send_dmr_data(args.dst, packet, SAP_PROPRIETARY)
            if wait_file_answer(link, args.dst, xfer, index) == FILE_ACK:
                break
            print(f"chunk {index}: no ack, try {attempt + 2}",
                  file=sys.stderr)
        else:
            raise LinkError(f"chunk {index} not acknowledged")
        print(f"{index + 1}/{len(chunks)}", file=sys.stderr)

    print(f"sent {path.name}, {len(body)} bytes")


class FileReceive:
    """One transfer being received, as the radio does: written in order,
    checked against the size and CRC-32 of the start."""

    def __init__(self, src: int, xfer: int, count: int, start: bytes):
        self.src, self.xfer, self.count = src, xfer, count
        self.size, self.crc = struct.unpack("<II", start[:8])
        # Behind a NUL: what a radio can beyond this program
        self.name = clean_file_name(start[8:].split(b"\0")[0]) or "file"
        self.data = bytearray()
        self.next = 1

    def valid_start(self) -> bool:
        return (len(self.name) > 0 and self.size <= FILE_SIZE_MAX
                and self.count == file_chunk_count(self.size))


def cmd_file_recv(link: Link, args) -> None:
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    current: Optional[FileReceive] = None
    link.set_events(EVENTS_DMR_DATA)
    print("waiting for files, ctrl-C to stop", file=sys.stderr)

    while True:
        for event in next_events(link):
            if event.type != EVT_DMR_DATA:
                continue
            src, _dst, sap, _group, data = decode_data_event(event.payload)
            pkt = parse_file_packet(data) if sap == SAP_PROPRIETARY else None
            if pkt is None or pkt[0] != FILE_DATA:
                continue
            _t, xfer, chunk, count, payload = pkt

            def reply(kind: int, number: int) -> None:
                link.send_dmr_data(src, file_packet(kind, xfer, number,
                                                    count), SAP_PROPRIETARY)

            if current is None:
                if chunk != 0 or len(payload) <= 8:
                    continue
                current = FileReceive(src, xfer, count, payload)
                if not current.valid_start():
                    reply(FILE_NAK, FILE_ABORT)
                    current = None
                    continue
                reply(FILE_ACK, 0)
            elif (src, xfer, count) != (current.src, current.xfer,
                                        current.count):
                continue
            elif chunk < current.next:
                reply(FILE_ACK, chunk)
                continue
            elif chunk > current.next:
                continue
            else:
                current.data += payload
                current.next += 1
                if current.next < current.count:
                    reply(FILE_ACK, chunk)
                    continue

            if current.next >= current.count:
                body = bytes(current.data)
                if len(body) != current.size \
                        or zlib.crc32(body) != current.crc:
                    reply(FILE_NAK, FILE_ABORT)
                    print("file check failed, dropped", file=sys.stderr)
                else:
                    (out / current.name).write_bytes(body)
                    reply(FILE_ACK, chunk)
                    print(f"received {current.name} from {src}, "
                          f"{len(body)} bytes")
                current = None


# -- the radio's own transfer (it sends files from, and into, its file system)

XFER_SEND, XFER_STATUS, XFER_CANCEL, XFER_ZONE_OUT, XFER_ZONE_IN, \
    XFER_SHARE = range(6)
XFER_STATES = ["idle", "active", "done", "failed"]


def cmd_xfer_send(link: Link, args) -> None:
    if args.group:
        head = struct.pack("<BIB", XFER_SHARE, args.dst, args.spare)
    else:
        head = struct.pack("<BI", XFER_SEND, args.dst)
    link.command(CMD_XFER, head + args.path.encode())
    print(f"sending {args.path} to {'TG ' if args.group else ''}{args.dst}")
    if not args.wait:
        return
    while True:
        time.sleep(1)
        st = xfer_status(link)
        print(f"{st['name']}: {st['chunk']}/{st['count']}"
              + xfer_files_text(st), file=sys.stderr)
        if st["state"] != "active":
            print(st["state"] + xfer_files_text(st))
            if st["state"] == "failed":
                raise LinkError("transfer failed: "
                                + status_text(st["error"]))
            return


def parse_xfer_status(data: bytes) -> dict:
    state, direction, chunk, count, retries, error, peer, generation = \
        struct.unpack("<BBHHBhII", data[:17])
    name, _, more = data[17:].partition(b"\0")
    more = more[:4].ljust(4, b"\0")  # Not there from an older radio
    return {"state": XFER_STATES[state] if state < len(XFER_STATES) else state,
            "direction": "send" if direction == 0 else "receive",
            "chunk": chunk, "count": count, "retries": retries,
            "error": error, "peer": peer, "generation": generation,
            "name": name.decode(errors="replace"),
            "file": more[0], "files": more[1], "refused": more[2],
            "waiting": more[3] != 0}


def xfer_status(link: Link) -> dict:
    return parse_xfer_status(link.command(CMD_XFER, bytes([XFER_STATUS, 1])))


def xfer_files_text(st: dict) -> str:
    text = f", file {st['file']} of {st['files']}" if st["files"] else ""
    if st["refused"]:
        text += f", {st['refused']} refused"
    return text + (", no answer, asking again" if st["waiting"] else "")


def cmd_xfer_status(link: Link, args) -> None:
    st = xfer_status(link)
    print(f"{st['state']} {st['direction']} {st['name']} "
          f"{st['chunk']}/{st['count']} peer {st['peer']} "
          f"retries {st['retries']}" + xfer_files_text(st)
          + (f", {status_text(st['error'])}" if st["error"] else ""))


def cmd_xfer_cancel(link: Link, args) -> None:
    link.command(CMD_XFER, bytes([XFER_CANCEL]))


def cmd_zone_export(link: Link, args) -> None:
    path = link.command(CMD_XFER, bytes([XFER_ZONE_OUT])
                        + struct.pack("<H", args.zone - 1))
    print(path.decode())


def cmd_zone_import(link: Link, args) -> None:
    data = link.command(CMD_XFER, bytes([XFER_ZONE_IN]) + args.path.encode())
    added, reused, skipped, zone = struct.unpack("<HHHH", data[:8])
    print(f"zone {zone}: {added} channels added, {reused} already there, "
          f"{skipped} lines skipped")


# -- A connection of the radio, by radio -------------------------------------

SHELL_GREETING = re.compile(rb"OpenRTX challenge: ([0-9a-f]{32})\r?\n")


def shell_answer(password: str, challenge: bytes) -> bytes:
    """Answer to the challenge of a radio's command line, which proves the
    password without sending it (docs/specs/net-clients.md, Command line)."""
    return hmac.digest(password.encode(), b"OpenRTX shell " + challenge,
                       "sha256").hex()[:32].encode()


def read_input(lines: "queue.Queue[bytes]") -> None:
    """Standard input, piece by piece; b"" at its end."""
    while True:
        data = os.read(sys.stdin.fileno(), 4096)
        lines.put(data)
        if not data:
            return


def nc_pieces(data: bytes, udp: bool) -> list[bytes]:
    if udp:     # A line is a datagram
        return [line for line in data.splitlines() if line]
    return [data[i:i + NET_PIECE] for i in range(0, len(data), NET_PIECE)]


class RadioConnection:
    """What `nc` does, without its input and output."""

    POLL_S = NET_POLL_S

    def __init__(self, link: Link, host: str, port: int, udp: bool) -> None:
        self.link = link
        self.udp = udp
        self.to_send: list[bytes] = []
        self.state = NET_STATES[0]
        self.limited = False
        link.command(CMD_NET, struct.pack("<BBH", NET_OPEN, int(udp), port)
                     + host.encode())

    def send(self, data: bytes) -> None:
        self.to_send += nc_pieces(data, self.udp)

    def step(self) -> bytes:
        """Send what can be sent; what was received."""
        data = self.link.command(CMD_NET, bytes([NET_STATUS]))
        state, flags, error = struct.unpack("<BBh", data[:4])
        name = NET_STATES[state] if state < len(NET_STATES) else str(state)
        if name != self.state:
            print(name, file=sys.stderr)
        self.state = name
        if (flags & NET_LIMITED) and not self.limited:
            print("waiting: the share of time on the air is used up",
                  file=sys.stderr)
        self.limited = bool(flags & NET_LIMITED)
        if name == "failed":
            raise LinkError(f"no connection: {status_text(error)}")
        received = b""
        if flags & NET_UNREAD:
            received = self.link.command(CMD_NET, bytes([NET_READ]))
        if (flags & NET_CAN_WRITE) and self.to_send:
            piece = self.to_send[0]
            taken, = struct.unpack("<H", self.link.command(
                CMD_NET, bytes([NET_WRITE]) + piece)[:2])
            if taken >= len(piece):
                self.to_send.pop(0)
            else:
                self.to_send[0] = piece[taken:]
        return received

    def close(self) -> None:
        self.link.command(CMD_NET, bytes([NET_CLOSE]))


class PcConnection:
    """As RadioConnection, with a socket of the PC: what `nc` does with
    -p udp, where the radio is a network card and refuses to connect for
    others (docs/specs/net-clients.md, From the PC)."""

    POLL_S = 0.02
    CONNECT_S = 15.0

    def __init__(self, host: str, port: int, udp: bool) -> None:
        self.udp = udp
        self.to_send: list[bytes] = []
        self.state = "open"
        if not 1 <= port <= 0xFFFF:
            raise LinkError("ports are 1 to 65535")
        if host.isascii() and host.isdigit():   # A DMR ID: 12.a.b.c
            if int(host) > 0xFFFFFF:
                raise LinkError(f"{host} is no DMR ID")
            host = socket.inet_ntoa(struct.pack(">I", 12 << 24 | int(host)))
        try:
            if udp:
                self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                self.socket.connect((host, port))
            else:
                self.socket = socket.create_connection((host, port),
                                                       self.CONNECT_S)
        except OSError as err:
            raise LinkError(f"no connection to {host}: {err}") from err
        self.socket.setblocking(False)

    def send(self, data: bytes) -> None:
        self.to_send += nc_pieces(data, self.udp)

    def step(self) -> bytes:
        """Send what can be sent; what was received."""
        try:
            with contextlib.suppress(BlockingIOError):
                while self.to_send:
                    taken = self.socket.send(self.to_send[0])
                    self.to_send[0] = self.to_send[0][taken:]
                    if not self.to_send[0]:
                        self.to_send.pop(0)
            with contextlib.suppress(BlockingIOError):
                received = self.socket.recv(4096)
                if not received and not self.udp:
                    self.state = "closed"
                return received
        except OSError as err:
            raise LinkError(f"the connection broke off: {err}") from err
        return b""

    def close(self) -> None:
        self.socket.close()


def net_addresses(link: Link) -> list[tuple[str, str]]:
    """All addresses of the radio and its PC, and what answers where, as
    the screen All addresses shows them."""
    rows: list[tuple[str, str]] = []
    while True:
        try:
            data = link.command(CMD_NET, bytes([NET_ADDRESSES, len(rows)]))
        except LinkError as err:
            if err.status == -ENOENT and rows:
                return rows
            raise
        name, _, value = data.decode("ascii", "replace").partition("\0")
        rows.append((name, value))


def cmd_net(link: Link, args) -> None:
    for name, value in net_addresses(link):
        print(f"  {name:<15} {value}" if value else name)


def is_udp_port(path: Optional[str]) -> bool:
    return path is not None and (path == "udp" or path.startswith("udp:"))


def cmd_nc(link: Optional[Link], args) -> None:
    """Without a link through a socket of the PC."""
    password = network_password() if args.shell else None
    typed: "queue.Queue[bytes]" = queue.Queue()
    seen = b""
    conn = (RadioConnection(link, args.host, args.net_port, args.udp) if link
            else PcConnection(args.host, args.net_port, args.udp))
    try:
        threading.Thread(target=read_input, args=(typed,), daemon=True).start()
        ended = False
        last = time.monotonic()
        while True:
            received = conn.step()
            if received:
                last = time.monotonic()
                sys.stdout.buffer.write(received)
                sys.stdout.buffer.flush()
            if password:
                seen = (seen + received)[-256:]
                challenge = SHELL_GREETING.search(seen)
                if challenge:
                    conn.send(shell_answer(password, challenge[1]) + b"\r\n")
                    password = None     # Once: a wrong one is not repeated
            while not typed.empty() and not password:
                data = typed.get()
                ended = ended or not data
                last = time.monotonic()
                conn.send(data)
            if conn.state == "closed" and not received:
                return
            if ended and not conn.to_send \
                    and time.monotonic() - last > args.wait:
                return
            time.sleep(0 if received else conn.POLL_S)
    finally:
        with contextlib.suppress(LinkError):
            conn.close()


# -- IP over DMR and M17 ------------------------------------------------------------

TUNSETIFF = 0x400454CA
IFF_TUN = 0x0001
IFF_NO_PI = 0x1000
MOTOROLA_NET = 12


DMR_ID_MAX = 16776415  # Above: gateways, all calls (TS 102 361-1 annex A)
TUN_CLEAR_POLL_S = 0.2  # Between two looks at the channel
TUN_CLEAR_LOOKS = 2     # Quiet looks in a row before a transmission


def ip_to_dmr_id(packet: bytes) -> Optional[int]:
    """DMR ID of the destination of an IPv4 packet: 12.N is radio N."""
    if len(packet) < 20 or packet[0] >> 4 != 4 or packet[16] != MOTOROLA_NET:
        return None
    return int.from_bytes(packet[17:20], "big")


class TunBridge:
    """Packets between a TUN interface and the radio.

    Whatever is written to the interface would be transmitted, so only a
    packet to one radio, or to a talkgroup the user named, goes out: a PC
    also sends broadcasts (12.255.255.255, all call) by itself.
    """

    def __init__(self, link, own: int, groups=(), rx_only: bool = False,
                 wait: float = 10, size: int = 8, confirmed: bool = False,
                 rate: Optional[str] = None) -> None:
        self.link = link
        self.own = own
        self.groups = frozenset(groups)
        self.rx_only = rx_only
        self.wait = wait
        self.confirmed = confirmed
        self.rate = rate
        self.outgoing: queue.Queue[bytes] = queue.Queue(maxsize=size)
        self.sent = self.received = self.dropped = 0

    def destination(self, packet: bytes) -> Optional[tuple[int, bool]]:
        """(DMR ID, group call) to send a packet to, None to drop it."""
        dst = ip_to_dmr_id(packet)
        if self.rx_only or dst is None or len(packet) > DMR_DATA_MTU:
            return None
        if dst in self.groups:
            return dst, True
        if not 0 < dst <= DMR_ID_MAX or dst == self.own:
            return None
        return dst, False

    def queue_packet(self, packet: bytes) -> None:
        """Take a packet of the PC; drop it like a router when it may not
        be sent, or the air is slower than the PC."""
        if self.destination(packet) is None:
            self.dropped += 1
            return
        try:
            self.outgoing.put_nowait(packet)
        except queue.Full:
            self.dropped += 1

    def channel_clear(self) -> bool:
        """Wait until nobody is heard on the channel; False if that takes
        longer than the longest wait."""
        end = time.monotonic() + self.wait
        quiet = 0
        while True:
            st = self.link.status()
            quiet = quiet + 1 if st["rssi"] < st["squelch"] else 0
            if quiet >= TUN_CLEAR_LOOKS:
                return True
            if time.monotonic() >= end:
                return False
            time.sleep(TUN_CLEAR_POLL_S)

    def send_next(self) -> None:
        """Transmit the oldest packet waiting."""
        packet = self.outgoing.get()
        dst, group = self.destination(packet)
        try:
            if self.wait > 0 and not self.channel_clear():
                raise LinkError("channel busy, packet dropped")
            self.link.send_dmr_data(dst, packet, SAP_IP, group,
                                    confirmed=self.confirmed and not group,
                                    rate=self.rate)
            self.sent += 1
        except LinkError as err:
            self.dropped += 1
            print(f"TX: {err}", file=sys.stderr)

    def packet_of(self, payload: bytes) -> Optional[bytes]:
        """The IP packet of a data event, None if it is not for the PC."""
        src, dst, sap, group, data = decode_data_event(payload)
        if sap != SAP_IP or src == self.own:
            return None
        if not group and dst != self.own:
            return None
        self.received += 1
        return data


def open_tun(name: str, own: int) -> int:
    """Create a TUN interface with the address of radio `own` (root)."""
    import fcntl
    import subprocess

    fd = os.open("/dev/net/tun", os.O_RDWR)
    fcntl.ioctl(fd, TUNSETIFF, struct.pack("16sH", name.encode(),
                                           IFF_TUN | IFF_NO_PI))
    # The kernel's own IPv6 packets have nowhere to go
    with contextlib.suppress(OSError):
        Path(f"/proc/sys/net/ipv6/conf/{name}/disable_ipv6").write_text("1")
    address = f"{MOTOROLA_NET}.{own >> 16}.{(own >> 8) & 0xFF}.{own & 0xFF}"
    for cmd in (["ip", "addr", "add", f"{address}/8", "dev", name],
                ["ip", "link", "set", name, "mtu", str(DMR_DATA_MTU), "up"]):
        subprocess.run(cmd, check=True)
    print(f"{name}: {address}/8, radio N is {MOTOROLA_NET}.N",
          file=sys.stderr)
    return fd


def cmd_tun(link: Link, args) -> None:
    st = link.status()
    own = st["dmr_id"]
    if own == 0:
        raise LinkError("set the radio's DMR ID first")
    if "squelch" not in st and args.wait > 0 and not args.rx_only:
        raise LinkError("this firmware does not report its squelch, so a "
                        "busy channel cannot be told: update it, or use "
                        "--rx-only or --wait 0")

    bridge = TunBridge(link, own, args.group, args.rx_only, args.wait,
                       args.queue, args.confirmed, args.rate)
    fd = open_tun(args.name, own)
    link.set_events(EVENTS_DMR_DATA)

    def sender() -> None:
        while True:
            bridge.send_next()

    threading.Thread(target=sender, daemon=True).start()

    try:
        while True:
            ready, _, _ = select.select([fd], [], [], 0.05)
            if ready:
                bridge.queue_packet(os.read(fd, 2048))

            for event in next_events(link, 0):
                if event.type != EVT_DMR_DATA:
                    continue
                packet = bridge.packet_of(event.payload)
                if packet is not None:
                    # Refused if it is no IP packet: noise of the air
                    with contextlib.suppress(OSError):
                        os.write(fd, packet)
    finally:
        print(f"{bridge.sent} sent, {bridge.received} received, "
              f"{bridge.dropped} dropped", file=sys.stderr)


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

# A 4 kB sector erase of the W25Q128 takes up to 400 ms (Winbond W25Q128FV
# datasheet, AC electrical characteristics, tSE)
NVM_ERASE_TIMEOUT_S = 2.0
BACKUP_BLOCK = 64 * 1024  # Read between two progress reports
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


def progress(text: str, done: int, total: int) -> None:
    print(f"\r{text}: {100 * done // max(total, 1):3d} %", end="",
          file=sys.stderr, flush=True)


def requests(link, cmd: int, payloads: list[bytes]) -> list[bytes]:
    """Responses to the commands: several in flight on a Link, one after the
    other on anything else with a command() (the tests' fake radios)."""
    if hasattr(link, "pipeline"):
        return link.pipeline(cmd, payloads)
    return [link.command(cmd, p) for p in payloads]


def nvm_read(link, area: int, offset: int, count: int) -> bytes:
    payloads = [struct.pack("<BIH", area, pos,
                            min(NVM_READ_MAX, offset + count - pos))
                for pos in range(offset, offset + count, NVM_READ_MAX)]
    return b"".join(requests(link, CMD_NVM_READ, payloads))


def nvm_read_area(link, area: NvmArea, text: str,
                  report: Callable[[str, int, int], None] = progress
                  ) -> bytes:
    """The whole area, BACKUP_BLOCK bytes at a time for the progress."""
    data = bytearray()
    while len(data) < area.size:
        data += nvm_read(link, area.index, len(data),
                         min(BACKUP_BLOCK, area.size - len(data)))
        report(text, len(data), area.size)
    return bytes(data)


def differing_ranges(a: bytes, b: bytes, block: int = 4096) -> list:
    """The [start, end) ranges where a and b differ, of equal length."""
    ranges: list[list[int]] = []
    for base in range(0, len(a), block):
        if a[base:base + block] == b[base:base + block]:
            continue
        for i in range(base, min(base + block, len(a))):
            if a[i] == b[i]:
                continue
            if ranges and ranges[-1][1] == i:
                ranges[-1][1] = i + 1
            else:
                ranges.append([i, i + 1])
    return [tuple(r) for r in ranges]


def format_ranges(ranges: list, limit: int = 8) -> str:
    text = ", ".join(f"0x{s:06x}-0x{e - 1:06x}" for s, e in ranges[:limit])
    if len(ranges) > limit:
        text += f" and {len(ranges) - limit} more"
    return text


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
            # Written again after a lost response: the same bits, harmless
            pages = []
            for page in range(0, len(want), NVM_WRITE_MAX):
                chunk = want[page:page + NVM_WRITE_MAX]
                if not (erase and chunk == b"\xff" * len(chunk)):
                    pages.append(struct.pack("<BI", area.index,
                                             offset + page) + chunk)
            requests(link, CMD_NVM_WRITE, pages)
            if nvm_read(link, area.index, offset, len(want)) != want:
                raise LinkError(f"{area.name}: read back differs at "
                                f"0x{offset:06x}")
            written += 1
        report(area.name, offset + len(want), area.size)
    return written, skipped


def radio_name(link) -> str:
    _, _, name = parse_ping(link.command(CMD_PING))
    return name.rstrip(b"\0").decode(errors="replace")


def same_radio(saved: Optional[str], name: str) -> bool:
    """Whether a backup of the radio called saved is one of name. Firmware of
    before 2027 gave the Plus the name in its factory data, MD-UV380."""
    return saved == name or {saved, name} == {"MD-UV380", "MD-UV390 Plus"}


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


def scope_command(link: Link, op: str, payload: bytes = b"") -> bytes:
    return link.command(CMD_SCOPE, bytes([SCOPE_OPS[op]]) + payload)


def fox_command(link: Link, op: str, payload: bytes = b"") -> bytes:
    return link.command(CMD_FOX_HUNT, bytes([FOX_OPS[op]]) + payload)


def print_scope_state(st: dict) -> None:
    if st["active"]:
        print(f"scope    open on {st['center'] / 1e6:.5f} MHz")
        if st["listen"]:
            print(f"listen   {st['freq'] / 1e6:.5f} MHz")
    else:
        print("scope    closed")
    print(f"sweep    {st['bins']} bins of {st['step_hz'] / 1e3:g} kHz, "
          f"waterfall {'on' if st['waterfall'] else 'off'}")
    if "wrap" in st:
        decay = f"{st['decay_db']} dB" if st["decay_db"] else "hold"
        edge = "wraps to the other band" if st["wrap"] \
            else "stops at the band edges"
        print(f"         {edge}, "
              f"settle {st['settle_us']} us, "
              f"{'keeps' if st['keep_first'] else 'drops'} the 1st reading")
        print(f"         peaks fall {decay}, bars up to {st['top_dbm']} dBm, "
              f"events every {st['event_ms']} ms")


def scope_settings(st: dict, args) -> bytes:
    """SET payload: the GET state with the options given changed; the
    variants only to firmware that reports them."""
    step, bins, waterfall = st["step_index"], st["bins_index"], st["waterfall"]
    if args.step is not None:
        step = SCOPE_STEPS_HZ.index(int(round(args.step * 1e3)))
    if args.bins is not None:
        bins = SCOPE_BINS.index(args.bins)
    if args.waterfall is not None:
        waterfall = args.waterfall == "on"
    payload = bytes([step, bins, waterfall])
    variants = (args.wrap, args.settle, args.first, args.decay, args.top)
    if "wrap" not in st:
        if any(v is not None for v in variants):
            raise LinkError("this firmware has no scope variants")
        return payload
    wrap, settle = st["wrap"], st["settle_index"]
    keep, decay, top = st["keep_first"], st["decay_index"], st["range_index"]
    if args.wrap is not None:
        wrap = args.wrap == "wrap"
    if args.settle is not None:
        settle = SCOPE_SETTLE_US.index(args.settle)
    if args.first is not None:
        keep = args.first == "keep"
    if args.decay is not None:
        decay = SCOPE_DECAYS.index(args.decay)
    if args.top is not None:
        top = SCOPE_TOPS.index(args.top)
    return payload + bytes([wrap, settle, keep, decay, top])


def fox_settings(st: dict, args) -> bytes:
    """SET payload, as scope_settings()."""
    beep, pitch = st["beep"], st["pitch_index"]
    if args.beep is not None:
        beep = args.beep == "on"
    if args.pitch is not None:
        pitch = FOX_PITCHES.index(args.pitch)
    payload = bytes([beep, pitch])
    variants = (args.volume, args.top, args.beep_period)
    if "volume" not in st:
        if any(v is not None for v in variants):
            raise LinkError("this firmware has no fox hunt variants")
        return payload
    volume, top, period = st["volume_index"], st["top_index"], \
        st["period_index"]
    if args.volume is not None:
        volume = FOX_VOLUMES.index(args.volume)
    if args.top is not None:
        top = FOX_TOPS.index(args.top)
    if args.beep_period is not None:
        period = FOX_PERIODS.index(args.beep_period)
    return payload + bytes([volume, top, period])


def events_payload(args) -> bytes:
    """EVENTS on, with the period asked, 0 for the radio's default."""
    return struct.pack("<BH", 1, args.period or 0)


def cmd_scope(link: Link, args) -> None:
    if args.op == "start":
        center = mhz(args.mhz) if args.mhz else 0
        scope_command(link, "start", struct.pack("<I", center))
    elif args.op == "stop":
        scope_command(link, "stop")
    elif args.op == "set":
        st = parse_scope_state(scope_command(link, "get"))
        scope_command(link, "set", scope_settings(st, args))
    elif args.op == "listen":
        freq = mhz(args.mhz) if args.mhz else 0
        scope_command(link, "listen", struct.pack("<I", freq))
    elif args.op == "read":
        print(sweep_text(parse_sweep(scope_command(link, "read"))))
    elif args.op == "watch":
        scope_command(link, "events", events_payload(args))
        print("watching sweeps, ctrl-C to stop", file=sys.stderr)
        while True:
            for event in next_events(link):
                if event.type == EVT_SCOPE:
                    print(sweep_text(parse_sweep(event.payload)))
            sys.stdout.flush()
    else:
        print_scope_state(parse_scope_state(scope_command(link, "get")))


def cmd_fox(link: Link, args) -> None:
    if args.op == "start":
        fox_command(link, "start")
    elif args.op == "stop":
        fox_command(link, "stop")
    elif args.op == "reset":
        fox_command(link, "reset")
    elif args.op == "set":
        st = parse_fox_state(fox_command(link, "get"))
        fox_command(link, "set", fox_settings(st, args))
    elif args.op == "watch":
        fox_command(link, "events", events_payload(args))
        print("watching the fox hunt, ctrl-C to stop", file=sys.stderr)
        while True:
            for event in next_events(link):
                if event.type == EVT_FOX_HUNT:
                    st = parse_fox_state(event.payload)
                    best = f"{st['max']}" if st["has_max"] else "-"
                    print(f"{time.strftime('%H:%M:%S')} {st['level']:4d} "
                          f"dBm, max {best}, {st['pitch']} Hz")
            sys.stdout.flush()
    else:
        print(fox_text(parse_fox_state(fox_command(link, "get"))))


def log_time(t: int) -> str:
    """The packed UTC time of an event record, eventlog_packTime()."""
    if t == 0:
        return "unknown time"
    return (f"{2000 + (t >> 26):04d}-{(t >> 22) & 0xF:02d}-"
            f"{(t >> 17) & 0x1F:02d} {(t >> 12) & 0x1F:02d}:"
            f"{(t >> 6) & 0x3F:02d}:{t & 0x3F:02d}")


def parse_log_record(data: bytes) -> dict:
    (t, freq, length, kind, mode, rssi, extra, src,
     dst) = LOG_RECORD.unpack(data)
    return {"time": t, "freq": freq & ~LOG_CONVERTER,
            "converter": bool(freq & LOG_CONVERTER), "length": length, "kind": kind,
            "mode": mode, "rssi": rssi, "extra": extra,
            "src": src.rstrip(b"\0").decode("ascii", "replace"),
            "dst": dst.rstrip(b"\0").decode("ascii", "replace")}


def log_average(r: dict) -> int | None:
    """Average level of a reception, dBm, None when the record has none."""
    if MODE_NAMES.get(r["mode"], "").startswith("DMR"):
        steps = (r["extra"] >> 4) & 7
        return r["rssi"] - 2 * (steps - 1) if steps else None
    return r["extra"] - 256 if r["extra"] else None


def log_record_text(r: dict) -> str:
    kind = LOG_KINDS.get(r["kind"], "?")
    text = (f"{log_time(r['time'])} {kind:3s} "
            f"{MODE_NAMES.get(r['mode'], '?'):6s} {r['freq'] / 1e6:10.5f} "
            f"{r['length'] / 10:6.1f} s")
    if r["kind"] == 1:
        text += f" {r['extra'] * 50} mW"
    elif r["kind"] == 2:
        text += f" {r['rssi']} dBm"
        average = log_average(r)
        if average is not None:
            text += f" (average {average})"
    if r["kind"] == 4:
        return f"{log_time(r['time'])} CRASH {r['src']}" + (
            f" at {r['dst']}" if r["dst"] else "")
    if r["src"] or r["dst"]:
        text += f" {r['src'] or '-'} > {r['dst'] or '-'}"
    if r["converter"]:
        text += " (tuned, with a converter)"
    return text


def parse_log_records(payload: bytes) -> list[dict]:
    """Count u8, then the records, as LOG READ and HEARD answer."""
    size = LOG_RECORD.size
    return [parse_log_record(payload[1 + i * size:1 + (i + 1) * size])
            for i in range(payload[0])]


def log_command(link: Link, op: str, payload: bytes = b"") -> bytes:
    return link.command(CMD_LOG, bytes([LOG_OPS[op]]) + payload)


def cmd_events(link: Link, args) -> None:
    if args.op == "info":
        count, appended, dropped, on = struct.unpack(
            "<IIIB", log_command(link, "info"))
        print(f"records  {count}, {appended} since boot, {dropped} dropped")
        print(f"log      {'on' if on else 'off'}")
    elif args.op == "read":
        first, left = args.first, args.count
        while left > 0:
            n = min(left, LOG_READ_MAX)
            recs = parse_log_records(log_command(
                link, "read", struct.pack("<IB", first, n)))
            for r in recs:
                print(log_record_text(r))
            if len(recs) < n:
                break
            first += n
            left -= n
    elif args.op == "heard":
        for r in parse_log_records(log_command(link, "heard")):
            print(f"{r['src']:9s} {MODE_NAMES.get(r['mode'], '?'):6s} "
                  f"{log_time(r['time'])}")
    elif args.op == "clear":
        log_command(link, "clear")
    elif args.op in ("on", "off"):
        log_command(link, "enable", bytes([args.op == "on"]))
    else:
        log_command(link, "events", b"\x01")
        print("watching the event log, ctrl-C to stop", file=sys.stderr)
        while True:
            for event in next_events(link):
                if event.type == EVT_LOG:
                    print(log_record_text(parse_log_record(
                        event.payload[4:4 + LOG_RECORD.size])))
            sys.stdout.flush()


def roll_time(text: str | None) -> float | None:
    """Seconds since 1970 of a time of /nets/current.csv, None without one."""
    try:
        return calendar.timegm(time.strptime(text or "", "%Y-%m-%d %H:%M:%S"))
    except ValueError:
        return None


def roll_lines(data: bytes, now: float, quiet: int) -> list[str]:
    """The list of a net, core/roll_call.h, with the minutes of silence."""
    lines = []
    for row in csv.DictReader(io.StringIO(data.decode("ascii", "replace"))):
        text = (f"{row.get('number') or '?':>3s} "
                f"{row.get('station') or '?':12s} {row.get('state') or '?':8s} "
                f"in {row.get('time_utc') or 'unknown'}")
        heard = roll_time(row.get("heard_utc"))
        if heard is not None and row.get("state") != "left":
            minutes = max(0, int(now - heard) // 60)
            text += f", heard {minutes} min ago"
            if minutes >= quiet:
                text += ", QUIET"
        lines.append(text)
    return lines


def cmd_net_control(link: Link, args) -> None:
    try:
        data = fs_read(link, ROLL_PATH)
    except LinkError as err:
        if err.status != -ENOENT:
            raise
        print("no net under way")
        return
    for line in roll_lines(data, time.time(), args.quiet):
        print(line)


def parse_shift(payload: bytes) -> dict:
    (region, auto, direction, rx, tx, offset, band_shift,
     usual) = struct.unpack("<BBBIIIiI", payload)
    return {"region": region + 1, "auto": auto, "direction": direction,
            "rx": rx, "tx": tx, "offset": offset, "band_shift": band_shift,
            "usual": usual}


def parse_tx_status(payload: bytes) -> dict:
    tx, ms, mw, mv, mic, timer, on = struct.unpack("<BIIHBHB", payload)
    return {"tx": tx, "ms": ms, "mw": mw, "mv": mv, "mic": mic,
            "timer": timer, "on": on}


def cmd_shift(link: Link, args) -> None:
    if args.op == "set":
        offset = round(args.offset * 1e6) if args.offset else 0
        link.command(CMD_SHIFT, bytes([SHIFT_SET,
                     SHIFT_DIRECTIONS.index(args.direction)])
                     + struct.pack("<I", offset))
    elif args.op == "settings":
        st = parse_shift(link.command(CMD_SHIFT, bytes([SHIFT_GET])))
        region = args.region if args.region else st["region"]
        auto = st["auto"] if args.auto is None else (args.auto == "on")
        link.command(CMD_SHIFT, bytes([SHIFT_SETTINGS, region - 1, auto]))
    elif args.op == "tx":
        st = parse_tx_status(link.command(CMD_SHIFT,
                                          bytes([SHIFT_TX_STATUS])))
        state = f"TX for {st['ms'] / 1000:.1f} s" if st["tx"] else "not in TX"
        timer = f"{st['timer']} s" if st["timer"] else "off"
        print(f"{state}, {st['mw']} mW, {st['mv'] / 1000:.2f} V, mic "
              f"{st['mic']}, timer {timer}, status line "
              f"{'on' if st['on'] else 'off'}")
    else:
        st = parse_shift(link.command(CMD_SHIFT, bytes([SHIFT_GET])))
        print(f"rx       {st['rx'] / 1e6:.5f} MHz")
        print(f"tx       {st['tx'] / 1e6:.5f} MHz, "
              f"{SHIFT_DIRECTIONS[st['direction']]} "
              f"{st['offset'] / 1e6:g} MHz")
        print(f"band     shift {st['band_shift'] / 1e6:+g} MHz, usual offset "
              f"{st['usual'] / 1e6:g} MHz")
        print(f"settings region {st['region']}, auto shift "
              f"{'on' if st['auto'] else 'off'}")


def parse_m17_status(payload: bytes) -> dict:
    (mode, locked, frames, bits, errors, corrected, heard, dest, cmd_send,
     cmd_length, busy) = M17_STATUS.unpack(payload)
    return {"bert": mode, "locked": locked, "frames": frames, "bits": bits,
            "errors": errors, "corrected": corrected,
            "heard": heard.rstrip(b"\0").decode("ascii", "replace"),
            "dest": dest.rstrip(b"\0").decode("ascii", "replace"),
            "cmd_send": cmd_send, "cmd_length": cmd_length, "busy": busy}


def m17_rate(num: int, den: int) -> str:
    return f"{100 * num / den:.3f} %" if den else "-"


def m17_status_text(st: dict) -> str:
    busy = M17_BUSY_WAITS_S[st["busy"]]
    return "\n".join([
        f"dest     {st['dest'] or '-'}",
        f"heard    {st['heard'] or '-'}",
        f"bert     {M17_BERT_MODES[st['bert']]}, "
        f"{'locked' if st['locked'] else 'no lock'}, {st['frames']} frames",
        f"bits     {st['bits']}, errors {st['errors']} "
        f"({m17_rate(st['errors'], st['bits'])}), channel "
        f"{m17_rate(st['errors'] + st['corrected'], st['bits'])}",
        f"commands {'now' if st['cmd_send'] else 'on PTT'}, "
        f"{M17_CMD_LENGTHS_MS[st['cmd_length']]} ms; busy wait "
        f"{f'{busy} s' if busy else 'off'}",
    ])


def m17_command(link: Link, op: str, payload: bytes = b"") -> bytes:
    return link.command(CMD_M17, bytes([M17_OPS[op]]) + payload)


def m17_link_payload(command: str, when: str, reflector: Optional[str],
                     module: Optional[str]) -> bytes:
    payload = bytes([M17_COMMANDS.index(command), M17_WHEN.index(when)])
    if command == "link":
        if not reflector or not module or len(module) != 1:
            raise LinkError("link needs --reflector and --module")
        payload += module.upper().encode() + reflector.upper().encode()
    return payload


def cmd_m17x(link: Link, args) -> None:
    if args.op == "bert":
        m17_command(link, "bert", bytes([M17_BERT_MODES.index(args.mode)]))
    elif args.op == "bert-clear":
        m17_command(link, "bert-clear")
    elif args.op in M17_COMMANDS:
        m17_command(link, "command", m17_link_payload(
            args.op, args.when, args.reflector, args.module))
    elif args.op == "dest":
        m17_command(link, "dest", (args.text or "").upper().encode())
    elif args.op == "settings":
        st = parse_m17_status(m17_command(link, "status"))
        send = st["cmd_send"] if args.send is None \
            else ("ptt", "now").index(args.send)
        length = st["cmd_length"] if args.length is None \
            else M17_CMD_LENGTHS_MS.index(args.length)
        busy = st["busy"] if args.busy is None \
            else M17_BUSY_WAITS_S.index(args.busy)
        m17_command(link, "settings", bytes([send, length, busy]))
    else:
        print(m17_status_text(parse_m17_status(m17_command(link, "status"))))


def parse_scan_lists(data: bytes) -> list:
    """Channel numbers, from 1, of each list; list 1 first."""
    size = 2 * SCAN_LIST_MAX
    lists = []
    for at in range(0, len(data) - size + 1, size):
        record = struct.unpack_from(f"<{SCAN_LIST_MAX}H", data, at)
        end = record.index(0) if 0 in record else SCAN_LIST_MAX
        lists.append(list(record[:end]))
    return lists


def build_scan_lists(lists) -> bytes:
    out = bytearray()
    for channels in lists:
        if len(channels) > SCAN_LIST_MAX:
            raise LinkError(f"a scan list has {SCAN_LIST_MAX} channels at "
                            "most")
        if not all(1 <= c <= 65535 for c in channels):
            raise LinkError("channel numbers go from 1 to 65535")
        out += struct.pack(f"<{SCAN_LIST_MAX}H", *channels,
                           *[0] * (SCAN_LIST_MAX - len(channels)))
    return bytes(out)


def cmd_scan_list(link, args) -> None:
    if (args.number is not None) and not 1 <= args.number <= 255:
        raise LinkError("scan lists go from 1 to 255")
    try:
        lists = parse_scan_lists(fs_read(link, SCAN_LISTS))
    except LinkError as e:
        if e.status != -ENOENT:
            raise
        lists = []
    if args.channels:
        while len(lists) < args.number:
            lists.append([])
        lists[args.number - 1] = ([] if args.channels == ["none"]
                                  else [int(c) for c in args.channels])
        data = build_scan_lists(lists)
        fs_parent(link, SCAN_LISTS)
        fs_put(link, SCAN_LISTS, data)
    for number, channels in enumerate(lists, 1):
        if (args.number is None and channels) or (args.number == number):
            print(f"scan list {number}: "
                  + (" ".join(map(str, channels)) or "empty"))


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
    elif action == "list":
        cmd_scan_list(link, args)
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


def read_trace(link: Link) -> str:
    """The trace kept across a reset, fetched a frame at a time."""
    text = ""
    first = 0
    while True:
        part = link.command(CMD_TRACE, bytes([first])).decode(errors="replace")
        events = sum(1 for line in part.splitlines() if line.startswith("b"))
        text += part
        if events == 0:
            return text
        first += events


def cmd_crash(link: Link, args) -> None:
    try:
        print(link.command(CMD_CRASH_REPORT).decode(errors="replace"))
    except LinkError:
        print("this platform keeps no crash log")
    try:
        trace = read_trace(link)
    except LinkError:
        return
    print("trace (b = boot number, seconds since that boot):")
    print(trace, end="")


def cmd_memory(link: Link, args) -> None:
    size, free, lowest = struct.unpack("<III", link.command(CMD_MEMORY))
    if size == 0:
        print("this platform does not count its heap")
        return
    print(f"heap     {size} bytes")
    print(f"free     {free} bytes now, {lowest} at the lowest since boot")
    print(f"peak use {size - lowest} bytes")


def thread_stacks(link: Link) -> list:
    """(name, size, lowest free) of each thread the radio has started."""
    data = link.command(CMD_STACKS)
    return [(name.rstrip(b"\0").decode(errors="replace"), size, free)
            for name, size, free in STACK_ENTRY.iter_unpack(data)]


def cmd_stacks(link: Link, args) -> None:
    stacks = thread_stacks(link)
    if not stacks:
        print("this platform does not profile its stacks")
        return
    print(f"{'thread':10} {'size':>6} {'peak':>6} {'free':>6}")
    for name, size, free in stacks:
        print(f"{name:10} {size:6} {size - free:6} {free:6}")


@dataclass
class SstvStatus:
    flags: int
    vis: int
    pictures: int
    rows: int
    last_row: int
    mode: str

    def describe(self) -> str:
        if self.pictures == 0:
            return "no picture since boot"
        if not self.flags & SSTV_SUPPORTED:
            return f"last VIS code {self.vis}: no such mode"
        state = "receiving" if self.flags & SSTV_RECEIVING else "ended"
        shown = "shown" if self.flags & SSTV_SHOWN else "not shown"
        return (f"{self.mode} (VIS {self.vis}), {state}, {self.rows} rows, "
                f"last row {self.last_row}, {shown}; "
                f"{self.pictures} pictures since boot")


def decode_sstv_status(data: bytes) -> SstvStatus:
    """The status that starts SSTV responses and events."""
    flags, vis, pictures, rows, last, mode = SSTV_STATUS.unpack_from(data)
    return SstvStatus(flags, vis, pictures, rows, last,
                      mode.rstrip(b"\0").decode(errors="replace"))


def sstv_status(link: Link) -> SstvStatus:
    return decode_sstv_status(link.command(CMD_SSTV, bytes([SSTV_OP_STATUS])))


def sstv_picture(link: Link, height: int) -> tuple[SstvStatus, list]:
    """Status and the screen rows, as lists of RGB565 values."""
    status = sstv_status(link)
    rows = []
    for y in range(height):
        data = link.command(CMD_SSTV, bytes([SSTV_OP_ROW, y]))
        pixels = data[SSTV_STATUS.size:]
        rows.append([v for (v,) in struct.iter_unpack("<H", pixels)])
    return status, rows


def sstv_settings(link: Link) -> tuple[bool, bool]:
    """(speaker on, TX from the screen)."""
    data = link.command(CMD_SSTV, bytes([SSTV_OP_GET_SETTINGS]))
    return bool(data[0]), bool(data[1])


def set_sstv_settings(link: Link, speaker: bool, screen: bool,
                      saver: Optional[tuple[str, int]] = None) -> None:
    """Set the settings; saver (mode name, count kept) only if given."""
    payload = bytes([SSTV_OP_SET_SETTINGS, int(speaker), int(screen)])
    if saver is not None:
        payload += bytes([SSTV_SAVE_MODES.index(saver[0]),
                          SSTV_KEEPS.index(saver[1])])
    link.command(CMD_SSTV, payload)


def sstv_saver_settings(link: Link) -> Optional[tuple[str, int]]:
    """(save mode name, pictures kept), None without the picture saver."""
    data = link.command(CMD_SSTV, bytes([SSTV_OP_GET_SETTINGS]))
    if len(data) < 4:
        return None
    return SSTV_SAVE_MODES[data[2]], SSTV_KEEPS[data[3]]


@dataclass
class SstvSaveStatus:
    busy: bool
    saved: int
    discarded: int
    failed: int
    dropped_rows: int

    def describe(self) -> str:
        return (f"saver {'writing' if self.busy else 'idle'}: "
                f"{self.saved} saved, {self.discarded} too short, "
                f"{self.failed} failed, {self.dropped_rows} rows dropped "
                f"since boot")


def sstv_save_status(link: Link) -> SstvSaveStatus:
    data = link.command(CMD_SSTV, bytes([SSTV_OP_SAVE_STATUS]))
    busy, saved, discarded, failed, dropped = struct.unpack("<BHHHH", data)
    return SstvSaveStatus(bool(busy), saved, discarded, failed, dropped)


def sstv_picture_number(name: str) -> Optional[int]:
    """Number of a saved picture's name, None for any other file."""
    if (len(name) < 10 or name[5] != "_" or not name[:5].isdigit()
            or not name.endswith(".bmp")):
        return None
    return int(name[:5])


def sstv_saved(link) -> list[FsEntry]:
    """The saved pictures, newest first; none when the directory is missing."""
    try:
        entries = fs_list(link, SSTV_DIR)
    except LinkError as err:
        if err.status != -ENOENT:
            raise
        return []
    pictures = [e for e in entries
                if not e.is_dir and sstv_picture_number(e.name) is not None]
    return sorted(pictures, key=lambda e: sstv_picture_number(e.name),
                  reverse=True)


def bmp_rows(data: bytes) -> list:
    """RGB565 rows of a saved picture: a 16-bit BMP with RGB565 masks, top-down
    or bottom-up. Rows missing at the end of a short file are black."""
    if len(data) < 66 or data[:2] != b"BM":
        raise LinkError("not a bitmap")
    offset, = struct.unpack_from("<I", data, 10)
    width, height, _planes, bits, compression = struct.unpack_from(
        "<iiHHI", data, 18)
    masks = struct.unpack_from("<III", data, 54)
    if bits != 16 or compression != 3 or masks != (0xF800, 0x07E0, 0x001F):
        raise LinkError("not an RGB565 bitmap")
    stride = (width * 2 + 3) & ~3
    rows = []
    for y in range(abs(height)):
        start = offset + y * stride
        raw = data[start:start + width * 2].ljust(width * 2, b"\0")
        rows.append([v for (v,) in struct.iter_unpack("<H", raw)])
    if height > 0:
        rows.reverse()
    return rows


def pick_saved(link, name: str) -> list[FsEntry]:
    """The saved pictures a name means: one name, latest or all."""
    saved = sstv_saved(link)
    if name == "all":
        return saved
    if name == "latest":
        if not saved:
            raise LinkError("no saved SSTV picture")
        return saved[:1]
    for entry in saved:
        if entry.name == name:
            return [entry]
    raise LinkError(f"{name}: no such saved SSTV picture in {SSTV_DIR}")


def write_picture(path: Path, data: bytes) -> None:
    """A saved picture as is (.bmp) or as a PNG (any other name)."""
    if path.suffix.lower() == ".bmp":
        path.write_bytes(data)
    else:
        path.write_bytes(png_bytes(bmp_rows(data)))


def rgb565_to_rgb(value: int) -> bytes:
    r = (value >> 11) & 0x1F
    g = (value >> 5) & 0x3F
    b = value & 0x1F
    return bytes([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)])


def read_screen(link: Link, timeout: float = 5.0) -> list:
    """The radio's screen as RGB565 rows."""
    rows = {}
    height = None
    deadline = time.monotonic() + timeout

    link.set_events(EVENTS_SCREEN)
    try:
        link.command(CMD_SCREEN)
        while height is None or len(rows) < height:
            if time.monotonic() > deadline:
                raise LinkError(f"only {len(rows)} rows of the screen came")
            for event in next_events(link):
                if event.type != EVT_SCREEN:
                    continue
                height = struct.unpack_from("<H", event.payload, 3)[0]
                for y, fmt, pixels in decode_screen_rows(event.payload):
                    if fmt == SCREEN_BW:
                        pixels = [0 if p else 0xFFFF for p in pixels]
                    rows[y] = pixels
    finally:
        link.set_events(0)

    return [rows[y] for y in sorted(rows)]


def cmd_screenshot(link: Link, args) -> None:
    rows = read_screen(link)
    Path(args.file).write_bytes(png_bytes(rows))
    print(f"{args.file}: {len(rows[0])}x{len(rows)}")


def png_bytes(rows: list) -> bytes:
    """An 8-bit RGB PNG of RGB565 rows, standard library only.

    Layout from the PNG specification (W3C, second edition, 5.2 signature,
    5.3 chunk layout, 11.2.2 IHDR: colour type 2 is truecolour), with filter
    type 0 on every row (9.2). https://www.w3.org/TR/2003/REC-PNG-20031110/
    """
    def chunk(kind: bytes, data: bytes) -> bytes:
        crc = binascii.crc32(kind + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + kind + data + \
            struct.pack(">I", crc)

    width = len(rows[0])
    raw = b"".join(b"\0" + b"".join(rgb565_to_rgb(p) for p in row)
                   for row in rows)
    header = struct.pack(">IIBBBBB", width, len(rows), 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def wait_sstv_end(link: Link) -> None:
    """Block until the radio reports the end of the picture."""
    print("waiting for the picture to end, ctrl-C to stop", file=sys.stderr)
    while True:
        for event in next_events(link, 1.0):
            if event.type == EVT_SSTV and event.payload[0] == SSTV_END:
                return


def cmd_sstv_status(link: Link, args) -> None:
    print(sstv_status(link).describe())


def cmd_sstv_saved(link: Link, args) -> None:
    """Pull saved pictures from the radio's file system."""
    entries = pick_saved(link, args.saved)
    if args.saved == "all":
        directory = Path(args.file)
        directory.mkdir(parents=True, exist_ok=True)
        for entry in entries:
            data = fs_read(link, fs_join(SSTV_DIR, entry.name))
            (directory / entry.name).write_bytes(data)
        print(f"{len(entries)} pictures to {directory}")
        return
    entry = entries[0]
    write_picture(Path(args.file), fs_read(link, fs_join(SSTV_DIR,
                                                         entry.name)))
    print(f"{entry.name} to {args.file}")


def cmd_sstv_list(link: Link, args) -> None:
    for entry in sstv_saved(link):
        print(f"{entry.size:9d}  {entry.name}")
    try:
        print(sstv_save_status(link).describe())
    except LinkError as err:
        if err.status != -ENOTSUP:
            raise


def cmd_sstv_delete(link: Link, args) -> None:
    entries = pick_saved(link, args.name)
    for entry in entries:
        fs_remove(link, fs_join(SSTV_DIR, entry.name))
    print(f"{len(entries)} pictures removed")


def cmd_sstv_save(link: Link, args) -> None:
    if args.saved is not None:
        cmd_sstv_saved(link, args)
        return
    status = sstv_status(link)
    if status.pictures == 0:
        raise LinkError("no SSTV picture received since boot")
    if args.wait and status.flags & SSTV_RECEIVING:
        wait_sstv_end(link)
        status = sstv_status(link)
    if not (status.flags & SSTV_SHOWN) and not args.force:
        raise LinkError("the last SSTV picture is not on the screen (a key "
                        "closed it, or another screen is open); --force "
                        "saves the screen anyway")
    status, rows = sstv_picture(link, args.height)
    Path(args.file).write_bytes(png_bytes(rows))
    print(f"{args.file}: {status.describe()}")


def bitmap_bytes(local: Path) -> bytes:
    """A bitmap of a local picture: a .bmp as it is, any other format
    converted with Pillow."""
    if local.suffix.lower() == ".bmp":
        return local.read_bytes()
    try:
        from PIL import Image
    except ImportError as err:
        raise LinkError("only .bmp files without Pillow (pip install pillow)"
                        ) from err
    import io as _io
    out = _io.BytesIO()
    image = Image.open(local).convert("RGB")
    image.thumbnail((320, 256))
    image.save(out, format="BMP")
    return out.getvalue()


def cmd_sstv_send(link: Link, args) -> None:
    """Send a picture over SSTV (setting sstv_tx_mode), from the radio's files or a
    local one uploaded first."""
    path = args.path
    if args.file:
        path = path or SSTV_TX_PATH
        fs_parent(link, path)
        fs_put(link, path, bitmap_bytes(Path(args.file)))
    if not path:
        raise LinkError("give the radio's path, or --file")
    link.command(CMD_SSTV, bytes([SSTV_OP_SEND]) + fs_path(path))
    print(f"sending {path} over SSTV, up to 5 minutes by its mode")


def cmd_sstv_settings(link: Link, args) -> None:
    speaker, screen = sstv_settings(link)
    saver = sstv_saver_settings(link)
    if (args.save is not None or args.keep is not None) and saver is None:
        raise LinkError("this radio does not save SSTV pictures")
    if any(v is not None for v in (args.speaker, args.source, args.save,
                                   args.keep)):
        if args.speaker is not None:
            speaker = args.speaker == "on"
        if args.source is not None:
            screen = args.source == "screen"
        if saver is not None:
            saver = (args.save if args.save is not None else saver[0],
                     args.keep if args.keep is not None else saver[1])
        set_sstv_settings(link, speaker, screen, saver)
        speaker, screen = sstv_settings(link)
        saver = sstv_saver_settings(link)
    text = (f"speaker {'on' if speaker else 'off'}, "
            f"TX source {'screen' if screen else 'test card'}")
    if saver is not None:
        text += f", save {saver[0]}, keep {saver[1]}"
    print(text)


def decode_c6000_status(payload: bytes) -> dict:
    """HR_C6000 modem status, of the command and of its event."""
    fields = C6000_STATUS_ENTRY.unpack(payload[:C6000_STATUS_ENTRY.size])
    names = ("modes", "state", "tx_sessions", "tx_slots", "tx_underruns",
             "tx_timeouts", "rx_blocks", "rx_restarts")
    st = dict(zip(names, fields))
    st["m17"] = bool(st["modes"] & 0x01)
    st["ysf"] = bool(st["modes"] & 0x02)
    st["tx_active"] = bool(st["state"] & 0x01)
    st["pa_on"] = bool(st["state"] & 0x02)
    st["rx_active"] = bool(st["state"] & 0x04)
    return st


def c6000_status(link: Link) -> dict:
    return decode_c6000_status(link.command(CMD_C6000,
                                            bytes([C6000_STATUS])))


def c6000_deviation(link: Link, mode: int) -> dict:
    """Deviation of a mode through the modem, and its modulation values."""
    data = link.command(CMD_C6000, bytes([C6000_GET_DEVIATION, mode]))
    names = ("target", "default", "mod1", "mod2", "clipped")
    dev = dict(zip(names, C6000_DEVIATION.unpack(data)))
    dev["clipped"] = bool(dev["clipped"])
    return dev


def c6000_set_deviation(link: Link, mode: int, hz: int) -> None:
    """Set the deviation setting of a mode in Hz, 0 for its default."""
    link.command(CMD_C6000, struct.pack("<BBH", C6000_SET_DEVIATION, mode,
                                        hz))


def c6000_options(link: Link) -> dict:
    """Settings of the modem, and whether its path can be chosen."""
    data = link.command(CMD_C6000, bytes([C6000_GET_OPTIONS]))
    opts = dict(zip(C6000_OPTIONS, data[1:1 + len(C6000_OPTIONS)]))
    opts["selectable"] = bool(data[0])
    return opts


def c6000_set_options(link: Link, opts: dict) -> None:
    """Write the settings of the modem, all of them."""
    link.command(CMD_C6000, bytes([C6000_SET_OPTIONS])
                 + bytes(opts[name] for name in C6000_OPTIONS))


def parse_c6000_option(name: str, value: str) -> int:
    """A value of a modem option, by its name or number."""
    if name in C6000_CHOICES:
        choices = C6000_CHOICES[name]
        if value in choices:
            return choices.index(value)
    if value in ("on", "chip"):
        return 1
    if value in ("off", "mcu"):
        return 0
    return int(value)


def print_c6000_options(opts: dict) -> None:
    for name in C6000_OPTIONS:
        value = opts[name]
        if name in C6000_CHOICES:
            value = C6000_CHOICES[name][value]
        elif name == "chip_path":
            value = "chip" if value else "mcu"
            if not opts["selectable"]:
                value += " (only path)"
        elif name != "rx_gain":
            value = "on" if value else "off"
        print(f"{name:14} {value}")


def print_c6000_status(st: dict) -> None:
    modes = [name for name in ("m17", "ysf") if st[name]]
    state = [name for name in ("tx_active", "pa_on", "rx_active")
             if st[name]]
    print(f"modes    {' '.join(modes) or 'none'}")
    print(f"state    {' '.join(state) or 'idle'}")
    print(f"TX       {st['tx_sessions']} sessions, {st['tx_slots']} slots, "
          f"{st['tx_underruns']} underruns, {st['tx_timeouts']} timeouts")
    print(f"RX       {st['rx_blocks']} blocks, {st['rx_restarts']} restarts")


def cmd_c6000(link: Link, args) -> None:
    if args.op == "status":
        print_c6000_status(c6000_status(link))
        return

    if args.op == "monitor":
        link.set_events(EVENTS_C6000)
        while True:
            for event in next_events(link, 1.0):
                if event.type == EVT_C6000:
                    print_c6000_status(decode_c6000_status(event.payload))
                    print()
        return

    if args.op == "options":
        opts = c6000_options(link)
        for pair in args.set:
            name, _, value = pair.partition("=")
            if name not in C6000_OPTIONS:
                raise SystemExit(f"unknown option {name}")
            opts[name] = parse_c6000_option(name, value)
        if args.set:
            c6000_set_options(link, opts)
            opts = c6000_options(link)
        print_c6000_options(opts)
        return

    mode = MODES[args.mode]
    if args.hz is not None:
        hz = 0 if args.hz == "default" else int(args.hz)
        c6000_set_deviation(link, mode, hz)
    dev = c6000_deviation(link, mode)
    clipped = ", clipped" if dev["clipped"] else ""
    print(f"{args.mode.upper()} {dev['target']} Hz (default "
          f"{dev['default']}), Mod1 {dev['mod1']} Mod2 {dev['mod2']}"
          f"{clipped}")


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
        start = time.monotonic()
        data = nvm_read_area(link, area, area.name)
        if args.verify:
            again = nvm_read_area(link, area, f"{area.name}, verify")
            ranges = differing_ranges(data, again)
            if ranges:
                print(file=sys.stderr)
                raise LinkError(f"{area.name}: two reads differ at "
                                f"{format_ranges(ranges)}")
        seconds = time.monotonic() - start
        print(f" ({seconds:.1f} s)", file=sys.stderr)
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
    if not same_radio(manifest["radio"], name):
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

# A change may erase blocks, up to 0.4 s each on a W25Q; a long directory or
# the usage of a full volume also takes its time
FS_TIMEOUT_S = 5.0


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
    return struct.unpack("<III", link.command(CMD_FS_INFO,
                                                  timeout=FS_TIMEOUT_S))


def fs_list(link, path: str = "/") -> list[FsEntry]:
    raw = fs_path(path)
    entries = []
    while True:
        # The radio reads the directory from its start for every page: half a
        # second for 60 files
        resp = link.command(CMD_FS_LIST, struct.pack("<H", len(entries)) + raw,
                            timeout=FS_TIMEOUT_S)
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
    """Write data to path in chunks; each appends at the end of the file. The
    radio stores the file with a chunk that is not full: an empty one follows
    where the last is, so that an error of storing it is seen here."""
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
        if len(chunk) < FS_WRITE_MAX:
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


def fs_remove_tree(link, path: str) -> int:
    """Remove a file, or a directory and everything in it, depth first: a
    directory's entries are listed in full before any is removed, and the
    directory goes last. Returns the number of entries removed."""
    fs_path(path)
    path = path.rstrip("/")
    if not path or any(part in ("", ".", "..")
                       for part in path[1:].split("/")):
        raise LinkError("recursive removal requires a non-root path without "
                        "empty, . or .. components")

    def remove_entry(current: str, entry_type: int) -> int:
        removed = 0
        if entry_type == FS_TYPE_DIR:
            entries = fs_list(link, current)
            for entry in entries:
                if (entry.name in ("", ".", "..") or "/" in entry.name or
                        "\ufffd" in entry.name or
                        entry.type not in (FS_TYPE_DIR, FS_TYPE_FILE)):
                    raise LinkError(f"{current}: invalid directory entry")
            for entry in entries:
                removed += remove_entry(fs_join(current, entry.name),
                                        entry.type)
        fs_remove(link, current)
        return removed + 1

    entry = fs_stat(link, path)
    if entry.type not in (FS_TYPE_DIR, FS_TYPE_FILE):
        raise LinkError(f"{path}: invalid file type")
    return remove_entry(path, entry.type)


def fs_mkdir(link, path: str) -> None:
    link.command(CMD_FS_MKDIR, fs_path(path), timeout=FS_TIMEOUT_S)


def fs_parent(link, path: str) -> None:
    """Create the directory a file goes in, if it is missing."""
    try:
        fs_mkdir(link, path.rsplit("/", 1)[0])
    except LinkError as err:
        if err.status != -EEXIST:
            raise


def fs_format(link) -> None:
    link.command(CMD_FS_FORMAT, FS_FORMAT_WORD, timeout=FS_TIMEOUT_S)


def fs_join(directory: str, name: str) -> str:
    return directory.rstrip("/") + "/" + name


# DMR user database, /db/users.bin (docs/specs/storage-on-fs.md, core/userdb.h)
# core/voice_data.h, core/voice_words.h
VOICE_FILES = (("voiceprompts.vpc", "/voice/prompts.vpc"),
               ("voicewords.vpw", "/voice/words.vpw"))

USERDB_PATH = "/db/users.bin"
USERDB_MAGIC = 0x4244554F  # "OUDB"
USERDB_VERSION = 1
USERDB_CALL_SIZE = 8
USERDB_NAME_SIZE = 13
USERDB_RECORD_SIZE = 3 + USERDB_CALL_SIZE + USERDB_NAME_SIZE
USERDB_ID_MAX = 0xFFFFFF

# Header names of the columns, lower case: radioid.net's user.csv first
USERDB_ID_COLUMNS = ("radio_id", "id", "radio id", "dmr id", "dmrid")
USERDB_CALL_COLUMNS = ("callsign", "call")
USERDB_NAME_COLUMNS = ("first_name", "name", "fname")


def userdb_ascii(text: str, size: int) -> bytes:
    """Text the radio's fonts can show: accents dropped, cut to size."""
    plain = unicodedata.normalize("NFKD", text.strip())
    data = plain.encode("ascii", errors="ignore")
    return data[:size].ljust(size, b"\0")


def userdb_column(header: list[str], names: tuple) -> int:
    lower = [h.strip().lower() for h in header]
    for name in names:
        if name in lower:
            return lower.index(name)
    raise LinkError(f"no column {names[0].upper()} in the CSV header")


def userdb_parse_csv(text: str, prefixes: Optional[list[str]] = None,
                     limit: Optional[int] = None) -> list[tuple]:
    """Users (id, callsign, name) of a CSV with a header row, ascending by
    ID: IDs out of range or not numbers dropped, a repeated ID keeps its
    first row, only IDs starting with one of the prefixes when given."""
    rows = csv.reader(io.StringIO(text))
    header = next(rows, None)
    if header is None:
        raise LinkError("empty CSV")
    id_col = userdb_column(header, USERDB_ID_COLUMNS)
    call_col = userdb_column(header, USERDB_CALL_COLUMNS)
    name_col = userdb_column(header, USERDB_NAME_COLUMNS)
    users = {}
    for row in rows:
        if len(row) <= max(id_col, call_col, name_col):
            continue
        field = row[id_col].strip()
        if not field.isdigit():
            continue
        if prefixes and not any(field.startswith(p) for p in prefixes):
            continue
        user_id = int(field)
        if not 1 <= user_id <= USERDB_ID_MAX or user_id in users:
            continue
        users[user_id] = (user_id, row[call_col].strip(),
                          row[name_col].strip())
    ordered = [users[k] for k in sorted(users)]
    return ordered[:limit] if limit is not None else ordered


def userdb_build(users: list[tuple]) -> bytes:
    """The database file of users ascending by ID."""
    head = struct.pack("<IHHI", USERDB_MAGIC, USERDB_VERSION,
                       USERDB_RECORD_SIZE, len(users))
    out = bytearray(head + struct.pack("<HH", binascii.crc_hqx(head, 0), 0))
    for user_id, call, name in users:
        out += user_id.to_bytes(3, "little")
        out += userdb_ascii(call, USERDB_CALL_SIZE)
        out += userdb_ascii(name, USERDB_NAME_SIZE)
    return bytes(out)


def userdb_from_args(args) -> bytes:
    text = Path(args.csv).read_text(encoding="utf-8", errors="replace")
    prefixes = args.prefix.split(",") if args.prefix else None
    users = userdb_parse_csv(text, prefixes, args.limit)
    if not users:
        raise LinkError("no users in the CSV")
    print(f"{len(users)} users, {users[0][0]} to {users[-1][0]}")
    return userdb_build(users)


def cmd_userdb_build(link, args) -> None:
    data = userdb_from_args(args)
    Path(args.out).write_bytes(data)
    print(f"{len(data)} bytes to {args.out}")


def userdb_import(link, data: bytes) -> None:
    """Copy the database to the radio and read it back."""
    fs_parent(link, USERDB_PATH)
    fs_put(link, USERDB_PATH, data)
    if fs_read(link, USERDB_PATH) != data:
        raise LinkError(f"{USERDB_PATH} reads back different")


def cmd_userdb_import(link: Link, args) -> None:
    data = userdb_from_args(args)
    userdb_import(link, data)
    print(f"{len(data)} bytes to {USERDB_PATH}, read back")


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


def cmd_voice(link: Link, args) -> None:
    files = [(Path(args.dir) / local, remote) for local, remote in VOICE_FILES]
    for local, remote in files:
        data = local.read_bytes()
        fs_parent(link, remote)
        fs_put(link, remote, data)
        print(f"{local.name}: {len(data)} bytes to {remote}")


def cmd_rm(link: Link, args) -> None:
    if args.recursive:
        count = fs_remove_tree(link, args.path)
        print(f"{args.path}: {count} entries removed")
    else:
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


def config_command(link, payload: bytes, **options) -> bytes:
    """A command that changes the settings or the codeplug: refused while
    the radio transmits or saves, so wait and ask again."""
    deadline = time.monotonic() + CONFIG_TX_WAIT_S
    told = False
    while True:
        try:
            return link.command(CMD_CONFIG, payload, **options)
        except LinkError as err:
            if err.status != -EBUSY:
                raise
            if time.monotonic() > deadline:
                raise LinkError("the radio is still busy, nothing was "
                                "changed: try again", -EBUSY) from err
        if not told:
            print("the radio is busy (saving or transmitting): waiting",
                  file=sys.stderr)
            told = True
        time.sleep(CONFIG_TX_POLL_S)


def config_reload(link) -> tuple[int, int, int]:
    """Have the radio read settings.ini again: (applied, skipped, first
    skipped line)."""
    return struct.unpack("<HHH", config_command(
        link, bytes([CONFIG_RELOAD]), timeout=FS_TIMEOUT_S))


USB_RETURN_S = 10.0  # Until the radio is back on USB


def config_save(link) -> None:
    """Have the radio write what was changed to settings.ini, so that the
    file read next is up to date."""
    deadline = time.monotonic() + CONFIG_SAVE_TIMEOUT_S
    while time.monotonic() < deadline:
        try:
            if link.command(CMD_CONFIG, bytes([CONFIG_SAVE]),
                            timeout=FS_TIMEOUT_S) == b"\x00":
                return
        except LinkError as err:
            if err.status == -ENOTSUP:
                return  # firmware before this command
            if err.status != -EBUSY:
                raise
        time.sleep(0.1)
    raise LinkError("the radio did not save its settings (it does not while "
                    "sending or scanning): try again")


def config_save_reconnected(port: Optional[str]) -> None:
    """Save after a setting, such as usb_sound, that has the radio connect to
    USB again."""
    deadline = time.monotonic() + USB_RETURN_S
    while True:
        time.sleep(0.5)
        try:
            link = Link(port or default_port(), None)
        except LinkError:
            if time.monotonic() > deadline:
                raise
            continue
        try:
            config_save(link)
            return
        except OSError:
            if time.monotonic() > deadline:
                raise
        finally:
            link.close()


def print_reload(report: tuple[int, int, int], what: str = "reloaded",
                 unit: str = "values") -> None:
    applied, skipped, first = report
    text = f"{what}: {applied} {unit} applied"
    if skipped:
        text += f", {skipped} lines skipped (first: line {first}, see the log)"
    print(text)


def unquote(value: str) -> str:
    """The value of a line of settings.ini without its quotes."""
    if len(value) >= 2 and value[0] == '"' and value[-1] == '"':
        return value[1:-1].replace('\\"', '"').replace("\\\\", "\\")
    return value


def config_set_direct(link, name: str, value: str) -> bool:
    """Set one setting at once, without the file. False when only the file
    can do it: another key, or an older firmware."""
    try:
        config_command(link, bytes([CONFIG_SET]) + name.encode() + b"\0"
                       + unquote(value).encode())
    except LinkError as err:
        if err.status in (-ENOENT, -ENOTSUP):
            return False
        reason = err
        if name.endswith("tx_lock") and err.status == -EPERM:
            reason = "only the keys of the radio switch this off"
        raise LinkError(f"{name}={value}: {reason}", err.status) from err
    return True


def config_pairs(pairs: list[str]) -> list[tuple[str, str]]:
    """The key=value arguments, all checked before the first is used."""
    out = []
    for pair in pairs:
        name, eq, value = pair.partition("=")
        if not eq:
            raise LinkError(f"{pair}: expected key=value")
        out.append((name.strip(), value.strip()))
    return out


def current_seen(lines: list[str], section: str) -> bool:
    return any(l.strip() == f"[{section}]" for l in lines)


def section_of(lines: list[str], key: str) -> Optional[str]:
    """The first section with this key, None when no section has it."""
    section = ""
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("["):
            section = stripped[1:stripped.find("]")]
        elif stripped.partition("=")[0].strip() == key and "=" in stripped:
            return section
    return None


def config_set_line(text: str, name: str, value: str) -> str:
    """Set 'key' (any section) or 'section.key' in the INI text, adding the
    key at the end of its section, or the section, when missing. Values
    with spaces, quotes or ';' are quoted, unless already in quotes."""
    section, _, key = name.rpartition(".")
    quoted = len(value) >= 2 and value[0] == '"' and value[-1] == '"'
    if not quoted and (any(c in value for c in ' ;"\\') or value == ""):
        value = '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'
    lines = text.split("\n")
    current = None
    last_of_section = None
    for i, line in enumerate(lines):
        stripped = line.strip()
        if stripped.startswith("["):
            current = stripped[1:stripped.find("]")]
            continue
        if section and current != section:
            continue
        if section and stripped:
            last_of_section = i
        k, eq, rest = stripped.partition("=")
        if eq and k.strip() == key:
            comment = ""
            if rest.lstrip().startswith('"'):
                end = rest.find('"', rest.find('"') + 1)
                tail = rest[end + 1:] if end >= 0 else ""
            else:
                tail = rest
            if ";" in tail:
                comment = " ;" + tail.split(";", 1)[1]
            lines[i] = f"{key} = {value}{comment}"
            return "\n".join(lines)
    if not section:
        raise LinkError(f"{key}: not in settings.ini (use section.key to add "
                        "it)")
    elsewhere = section_of(lines, key)
    if elsewhere is not None:
        raise LinkError(f"{key}: is in section {elsewhere}, not {section}")
    if last_of_section is None and current_seen(lines, section):
        last_of_section = next(i for i, l in enumerate(lines)
                               if l.strip() == f"[{section}]")
    if last_of_section is None:
        lines += ["", f"[{section}]", f"{key} = {value}"]
    else:
        lines.insert(last_of_section + 1, f"{key} = {value}")
    return "\n".join(lines)


def rec_path(name: str) -> str:
    return name if name.startswith("/") else f"{REC_DIR}/{name}"


def print_rec_status(resp: bytes) -> None:
    state, flags, frames, dropped, name_len = struct.unpack("<BBIIB",
                                                            resp[:11])
    name = resp[11:11 + name_len].decode(errors="replace")
    shown = [text for bit, text in REC_FLAGS.items() if flags & bit]
    print(f"{REC_STATES.get(state, state)}  {name or '-'}  frames {frames}"
          f" ({frames * 20 / 1000:.1f} s)  dropped {dropped}"
          f"  [{', '.join(shown)}]")


def cmd_rec(link: Link, args) -> None:
    if args.op == "status":
        print_rec_status(link.command(CMD_RECORDER, bytes([REC_STATUS])))
    elif args.op == "start":
        link.command(CMD_RECORDER, bytes([REC_RECORD, 1 if args.mic else 0]))
        print("recording the " + ("microphone" if args.mic else "radio"))
    elif args.op == "stop":
        link.command(CMD_RECORDER, bytes([REC_STOP]))
    elif args.op == "pause":
        link.command(CMD_RECORDER, bytes([REC_PAUSE]))
    elif args.op in ("play", "send"):
        op = REC_PLAY if args.op == "play" else REC_SEND
        link.command(CMD_RECORDER, bytes([op]) + rec_path(args.name).encode())
    elif args.op == "ls":
        for entry in fs_list(link, REC_DIR):
            print(f"{entry.size:10d}  {entry.name}")
    else:
        path = rec_path(args.name)
        local = args.local or path.rsplit("/", 1)[-1]
        Path(local).write_bytes(fs_read(link, path))
        print(f"{path} -> {local}")


def cmd_config(link: Link, args) -> None:
    if args.op == "set":
        args.pairs = [p for p in config_pairs(args.pairs)
                      if not config_set_direct(link, *p)]
        if not args.pairs:
            try:
                config_save(link)
            except OSError:
                link.port.close()  # Else the radio returns as another port
                config_save_reconnected(args.port)
            return
    if args.op in ("pull", "get", "set"):
        config_save(link)
    if args.op == "pull":
        Path(args.file).write_bytes(fs_read(link, CONFIG_SETTINGS_PATH))
        print(f"{CONFIG_SETTINGS_PATH} -> {args.file}")
    elif args.op == "push":
        fs_put(link, CONFIG_SETTINGS_PATH, Path(args.file).read_bytes())
        print_reload(config_reload(link))
    elif args.op == "reload":
        print_reload(config_reload(link))
    elif args.op == "export":
        link.command(CMD_CONFIG, bytes([CONFIG_EXPORT]),
                     timeout=CODEPLUG_TIMEOUT_S, once=True)
        print("codeplug written to /config/channels.csv, contacts.csv, "
              "zones.csv")
    elif args.op == "import":
        mask = 0
        for name in args.files or CONFIG_CSV_FILES:
            if name not in CONFIG_CSV_FILES:
                sys.exit(f"unknown file {name}: channels, contacts or zones")
            mask |= CONFIG_CSV_FILES[name]
        print_reload(struct.unpack("<HHH", config_command(
            link, bytes([CONFIG_IMPORT, mask]),
            timeout=CODEPLUG_TIMEOUT_S, once=True)),
            "imported", "rows")
    elif args.op == "get":
        print(fs_read(link, CONFIG_SETTINGS_PATH).decode(errors="replace"),
              end="")
    else:
        try:
            text = fs_read(link, CONFIG_SETTINGS_PATH).decode()
        except LinkError as err:
            # A new file system has no settings.ini until the first save
            if err.status != -ENOENT:
                raise
            text = ""
            try:
                fs_mkdir(link, os.path.dirname(CONFIG_SETTINGS_PATH))
            except LinkError:
                pass  # the folder is there, only the file is missing
        for name, value in args.pairs:
            text = config_set_line(text, name, value)
        fs_put(link, CONFIG_SETTINGS_PATH, text.encode())
        print_reload(config_reload(link))


def profile_names(link) -> list[str]:
    """The settings profiles on the radio."""
    try:
        entries = fs_list(link, PROFILE_DIR)
    except LinkError as err:
        if err.status == -ENOENT:
            return []
        raise
    return [e.name[:-len(PROFILE_EXT)] for e in entries
            if e.name.endswith(PROFILE_EXT)]


def profile_diff(link, name: str) -> list[tuple[str, bool]]:
    """The settings a profile would change, and whether each must be asked
    for: it could make the radio transmit, or lifts a limit."""
    changes: list[tuple[str, bool]] = []
    while True:
        resp = config_command(
            link, struct.pack("<BH", CONFIG_PROFILE_DIFF, len(changes))
            + name.encode(), timeout=FS_TIMEOUT_S)
        lines = resp[2:].decode().split()
        changes += [(line.lstrip("!"), line.startswith("!"))
                    for line in lines]
        if not lines or len(changes) >= struct.unpack("<H", resp[:2])[0]:
            return changes


def ini_values(text: str) -> dict[str, str]:
    """The key = value lines of a settings file, without the VFOs."""
    values = {}
    section = ""
    for line in text.splitlines():
        line = line.strip()
        if line.startswith("["):
            section = line
        elif "=" in line and line[0] not in ";#" and "vfo" not in section:
            key, value = line.split("=", 1)
            value = value.strip()
            quoted = re.match(r'"(?:[^"\\]|\\.)*"', value)
            values[key.strip()] = (quoted.group() if quoted
                                   else value.split(";")[0].strip())
    return values


def cmd_profile(link: Link, args) -> None:
    if args.op == "list":
        names = profile_names(link)
        print("\n".join(names) if names else "no profiles")
    elif args.op == "save":
        config_command(link, bytes([CONFIG_PROFILE_SAVE]) + args.name.encode(),
                       timeout=FS_TIMEOUT_S)
        print(f"saved as {PROFILE_DIR}/{args.name}{PROFILE_EXT}")
    elif args.op == "rm":
        fs_remove(link, f"{PROFILE_DIR}/{args.name}{PROFILE_EXT}")
    elif args.op == "load":
        flags = PROFILE_ALL if args.all else 0
        changed, left, skipped = struct.unpack("<HHH", config_command(
            link, bytes([CONFIG_PROFILE_LOAD, flags]) + args.name.encode(),
            timeout=FS_TIMEOUT_S))
        print(f"{args.name}: {changed} settings changed")
        if left:
            print(f"{left} left as they were: they could make the radio "
                  f"transmit or lift a limit. 'profile diff {args.name}' "
                  "shows them, --all switches them too")
        if skipped:
            print(f"{skipped} lines of the file skipped, see the log")
    else:
        changes = profile_diff(link, args.name)
        config_save(link)
        now = ini_values(fs_read(link, CONFIG_SETTINGS_PATH).decode())
        wanted = ini_values(fs_read(
            link, f"{PROFILE_DIR}/{args.name}{PROFILE_EXT}").decode())
        for name, asks in changes:
            print(f"{'!' if asks else ' '} {name}: {now.get(name, '?')} -> "
                  f"{wanted.get(name, '?')}")
        if not changes:
            print("nothing differs")
        elif any(asks for _, asks in changes):
            print("! only with 'profile load --all'")


def config_csv_put(link, path: str, text: str) -> None:
    """Write a file of /config, which may not be there yet."""
    try:
        fs_mkdir(link, os.path.dirname(path))
    except LinkError:
        pass  # it is there; if not, the next step says so
    fs_put(link, path, text.encode())


def zone_place_rows(link) -> list[list[str]]:
    """The zone, latitude, longitude and radius of each line."""
    try:
        text = fs_read(link, ZONE_PLACE_PATH).decode()
    except LinkError as err:
        if err.status == -ENOENT:
            return []
        raise
    return [row for row in csv.reader(text.splitlines())
            if len(row) == 4 and row != ZONE_PLACE_COLUMNS
            and not row[0].startswith("#")]


def cmd_zone_place(link: Link, args) -> None:
    rows = zone_place_rows(link)
    if args.op == "list":
        for zone, lat, lon, radius in rows:
            print(f"{zone}: {lat}, {lon}, {float(radius):g} km")
        if not rows:
            print("no zone has a place")
        return

    others = [row for row in rows if row[0] != args.zone]
    if args.op == "rm":
        if len(others) == len(rows):
            raise LinkError(f"{args.zone} has no place")
    else:
        if (abs(args.lat) > 90 or abs(args.lon) > 180
                or not ZONE_RADIUS_KM[0] <= args.radius <= ZONE_RADIUS_KM[1]):
            raise LinkError("latitude, longitude or radius out of range")
        others.append([args.zone, f"{args.lat:.6f}", f"{args.lon:.6f}",
                       f"{args.radius:.3f}"])
    out = io.StringIO()
    csv.writer(out, lineterminator="\n").writerows(
        [ZONE_PLACE_COLUMNS] + others)
    config_csv_put(link, ZONE_PLACE_PATH, out.getvalue())


def shortcut_rows(link) -> list[list[str]]:
    """The digit, kind and target of each line of the shortcut file."""
    try:
        text = fs_read(link, SHORTCUT_PATH).decode()
    except LinkError as err:
        if err.status == -ENOENT:
            return []
        raise
    return [row for row in csv.reader(text.splitlines())
            if len(row) == 3 and not row[0].startswith("#")]


def cmd_shortcut(link: Link, args) -> None:
    rows = shortcut_rows(link)
    if args.op == "list":
        for digit, kind, target in sorted(rows):
            print(f"{digit}  {kind:8} {target}")
        if not rows:
            print("no shortcuts")
        return

    rows = [row for row in rows if row[0] != str(args.digit)]
    if args.op == "set":
        if not 0 < len(args.target.encode()) <= SHORTCUT_TARGET_MAX:
            raise LinkError(f"a target has 1 to {SHORTCUT_TARGET_MAX} "
                            "characters")
        rows.append([str(args.digit), args.kind, args.target])
    out = io.StringIO()
    out.write("# digit,kind,target\n")
    csv.writer(out, lineterminator="\n").writerows(sorted(rows))
    config_csv_put(link, SHORTCUT_PATH, out.getvalue())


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
        check_backup(link, Path(args.backup))
    fs_format(link)
    print("file system formatted and mounted")


# -- Codeplug migration into files --------------------------------------------

EMULATOR_NAME = "Linux"          # The emulator holds no stock data
BACKUP_MAX_AGE_S = 3600          # docs/specs/flash-files.md, migration step 1
SPOT_CHECK_UNITS = 32            # Erase units of a large area compared
SMALL_AREA_MAX = 4096            # Areas compared whole (calibration, ...)


def check_backup(link, src: Path, now: Optional[float] = None) -> dict:
    """Refuse unless src holds a backup made with --verify in the last hour,
    of this radio, whose files match their checksums and whose areas match
    the radio: small ones whole, large ones at SPOT_CHECK_UNITS places."""
    try:
        manifest = json.loads((src / MANIFEST).read_text())
    except (OSError, ValueError) as err:
        raise LinkError(f"no readable backup in {src}: {err}")

    problems = []
    if not manifest.get("verified"):
        problems.append("the backup was made without --verify")
    name = radio_name(link)
    if not same_radio(manifest.get("radio"), name):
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
        else:
            unit = area.erase_size or NVM_READ_MAX
            units = area.size // unit
            offsets = [(i * units // SPOT_CHECK_UNITS) * unit
                       for i in range(min(SPOT_CHECK_UNITS, units))]
        for offset in offsets:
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
    check_backup(link, src)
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


def cmd_run(link: Link, args) -> None:
    import rtxctl_script

    path = args.file
    try:
        text = Path(path).read_text(encoding="utf-8")
        statements = rtxctl_script.parse(text, path)
    except OSError as err:
        raise LinkError(str(err)) from None
    except rtxctl_script.ScriptError as err:
        raise LinkError(str(err)) from None
    parser = build_parser()

    def run_one(argv: list[str]) -> None:
        try:
            sub = parser.parse_args(argv)
        except SystemExit:
            raise rtxctl_script.CommandFailed(
                "bad command: " + " ".join(argv)) from None
        if sub.func is cmd_run:
            raise rtxctl_script.CommandFailed("run inside a script")
        sub.func(None if getattr(sub, "offline", False) else link, sub)

    try:
        failures = rtxctl_script.execute(statements, run_one, path,
                                         args.keep_going)
    except rtxctl_script.ScriptError as err:
        raise LinkError(str(err)) from None
    if failures:
        raise LinkError(f"{failures} command(s) failed in {path}")


# -- Scripts on the radio ---------------------------------------------------------
#
# docs/specs/automation.md. The radio compiles and runs them; here they are
# only copied, started and watched.

SCRIPT_DIR = "/scripts"
SCRIPT_LOG_DIR = SCRIPT_DIR + "/log"
SCRIPT_SUFFIX = ".rtx"
SCRIPT_NAME_MAX = 23
SCRIPT_POLL_S = 0.25


def script_name(name: str) -> str:
    """The name on the radio, from a name or a path of the PC."""
    name = Path(name).name.removesuffix(SCRIPT_SUFFIX)
    if (not name or name.startswith(".")
            or len(name.encode()) > SCRIPT_NAME_MAX):
        raise LinkError(f"{name!r}: script names have 1 to "
                        f"{SCRIPT_NAME_MAX} characters")
    return name


def script_command(link, op: int, payload: bytes = b"") -> bytes:
    """A command to the scripts; errors in a script name their line."""
    try:
        # Not sent twice: a start would then find the script running
        return link.command(CMD_SCRIPT, bytes([op]) + payload,
                            timeout=FS_TIMEOUT_S, once=True)
    except LinkError as err:
        if len(err.data) < 2:
            raise
        (line,) = struct.unpack("<H", err.data[:2])
        text = err.data[2:].decode(errors="replace")
        raise LinkError(f"line {line}: {text}" if line else text,
                        err.status) from None


def script_status(link) -> dict:
    running, boot, crashed, tx = script_command(link, SCRIPT_STATUS)[:4]
    return {"running": running, "boot": bool(boot), "crashed": bool(crashed),
            "tx": bool(tx)}


def script_list(link) -> list[tuple[str, bool, bool]]:
    """Name, running and start at power-on of each script."""
    scripts = []
    while True:
        try:
            data = script_command(link, SCRIPT_LIST,
                                  struct.pack("<H", len(scripts)))
        except LinkError as err:
            if err.status == -ENOENT:
                return scripts
            raise
        scripts.append((data[2:].decode(errors="replace"), bool(data[0]),
                        bool(data[1])))


def script_output(link, position: int) -> tuple[int, str]:
    data = script_command(link, SCRIPT_OUTPUT, struct.pack("<I", position))
    return (struct.unpack("<I", data[:4])[0],
            data[4:].decode(errors="replace"))


def script_put(link, path: str, name: Optional[str]) -> str:
    try:
        data = Path(path).read_bytes()
    except OSError as err:
        raise LinkError(str(err)) from None
    name = script_name(name or path)
    target = f"{SCRIPT_DIR}/{name}{SCRIPT_SUFFIX}"
    fs_parent(link, target)
    fs_put(link, target, data)
    return name


def script_follow(link, position: int, name: Optional[str] = None) -> None:
    """Print the output; with a name until that script ends."""
    while True:
        running = name is None or any(
            entry[0] == name and entry[1] for entry in script_list(link))
        position, text = script_output(link, position)
        print(text, end="", flush=True)
        if not running:
            return
        time.sleep(SCRIPT_POLL_S)


def cmd_script(link: Link, args) -> None:
    op = args.op
    if op == "ls":
        for name, running, autostart in script_list(link):
            print(f"{name:{SCRIPT_NAME_MAX}}  "
                  f"{'running' if running else 'stopped'}"
                  f"{'  at power-on' if autostart else ''}")
        st = script_status(link)
        print(f"start at power-on: {'on' if st['boot'] else 'off'}, "
              f"may transmit: {'yes' if st['tx'] else 'no'}")
        if st["crashed"]:
            print("the radio crashed as they started: none starts until "
                  "'script clear'")
    elif op == "put":
        name = script_put(link, args.file, args.name)
        script_command(link, SCRIPT_CHECK, name.encode())
        print(f"{name}: no errors")
    elif op == "check":
        script_command(link, SCRIPT_CHECK, script_name(args.name).encode())
        print("no errors")
    elif op == "start":
        script_command(link, SCRIPT_START, script_name(args.name).encode())
    elif op == "stop":
        name = script_name(args.name) if args.name else ""
        script_command(link, SCRIPT_STOP, name.encode())
    elif op == "run":
        name = script_put(link, args.file, None)
        # What came before is not of this run
        position, _ = script_output(link, 0)
        script_command(link, SCRIPT_START, name.encode())
        try:
            script_follow(link, position, name)
        except KeyboardInterrupt:
            script_command(link, SCRIPT_STOP, name.encode())
            raise
    elif op == "output":
        script_follow(link, 0)
    elif op == "log":
        path = f"{SCRIPT_LOG_DIR}/{script_name(args.name)}.log"
        sys.stdout.write(fs_read(link, path).decode(errors="replace"))
    elif op == "autostart":
        script_command(link, SCRIPT_AUTOSTART, bytes([args.state == "on"])
                       + script_name(args.name).encode())
    elif op == "rm":
        fs_remove(link, f"{SCRIPT_DIR}/{script_name(args.name)}"
                        f"{SCRIPT_SUFFIX}")
    elif op == "clear":
        script_command(link, SCRIPT_CLEAR)


# -- Demo -------------------------------------------------------------------------


def demo(link):
    import rtxctl_demo
    # Not the module by its name: this one may be __main__
    return rtxctl_demo.Demo(sys.modules[__name__], link)


def cmd_demo_install(link: Link, args) -> None:
    demo(link).install(args.force, args.dry_run)


def cmd_demo_remove(link: Link, _args) -> None:
    demo(link).remove()


def cmd_demo_settings(link: Link, args) -> None:
    if args.state == "on":
        demo(link).settings_on()
    else:
        demo(link).settings_off()


# -- Keyed remotes and sensors ----------------------------------------------------

(OOK_STATUS, OOK_HEARD, OOK_UNKNOWN, OOK_START, OOK_STOP, OOK_SAMPLES,
 OOK_TIMES, OOK_CLEAR) = range(8)
OOK_STATUS_FORMAT = "<HhBBBIII"
OOK_STATUS_FIELDS = ("noise", "level", "carrier", "capture", "devices",
                     "generation", "times", "samples")
OOK_HEARD_FORMAT = "<IHBBIhHBBBBB"
OOK_HEARD_FIELDS = ("age_ms", "repeats", "kind", "flags", "id", "temperature",
                    "pulse_us", "channel", "humidity", "protocol", "argument",
                    "extra")
OOK_RATE = 24000
OOK_KIND_UNKNOWN = 0
OOK_POLL_S = 0.3
OOK_READ_PAUSE_S = 0.005  # Of samples: 170 ms of them fit in a few reads


def ook_command(link: Link, op: int, payload: bytes = b"") -> bytes:
    try:
        return link.command(CMD_OOK_RX, bytes([op]) + payload)
    except LinkError as err:
        if err.status == -EPERM:
            raise LinkError("the radio does not receive OOK: rtxctl.py mode "
                            "ook, setting ook_rx", err.status) from err
        raise


def ook_status(link: Link) -> dict:
    payload = ook_command(link, OOK_STATUS)
    size = struct.calcsize(OOK_STATUS_FORMAT)
    if len(payload) < size:
        raise LinkError("short OOK response")
    return dict(zip(OOK_STATUS_FIELDS,
                    struct.unpack(OOK_STATUS_FORMAT, payload[:size])))


def ook_heard(link: Link, index: int):
    """A device of the radio's list, None past its end."""
    try:
        payload = ook_command(link, OOK_HEARD, bytes([index]))
    except LinkError as err:
        if err.status == -ENOENT:
            return None
        raise
    size = struct.calcsize(OOK_HEARD_FORMAT)
    if len(payload) < size:
        raise LinkError("short OOK response")
    heard = dict(zip(OOK_HEARD_FIELDS,
                     struct.unpack(OOK_HEARD_FORMAT, payload[:size])))
    heard["text"] = payload[size:].decode("ascii", errors="replace")
    return heard


def ook_unknown(link: Link) -> list[int]:
    """On and off times of the last unknown frame, us."""
    times: list[int] = []
    while True:
        payload = ook_command(link, OOK_UNKNOWN, struct.pack("<H", len(times)))
        if not payload:
            return times
        times += struct.unpack(f"<{len(payload) // 2}h", payload)


def ook_text(heard: dict) -> str:
    return (f"{heard['text']}, {heard['repeats']} times, "
            f"{heard['age_ms'] / 1000:.0f} s ago")


def ook_read(link: Link, op: int, position: int) -> tuple[int, list[int]]:
    """Samples or times from a position on; the position given is a later one
    if the radio has overwritten what was asked for."""
    payload = ook_command(link, op, struct.pack("<I", position))
    if len(payload) < 4:
        raise LinkError("short OOK response")
    count = (len(payload) - 4) // 2
    return (struct.unpack("<I", payload[:4])[0],
            list(struct.unpack(f"<{count}h", payload[4:4 + 2 * count])))


def ook_stream(link: Link, op: int, position: int, seconds: float):
    """Yield (samples lost, samples) for some seconds, or until ctrl-C."""
    end = time.monotonic() + seconds
    try:
        while time.monotonic() < end:
            start, numbers = ook_read(link, op, position)
            if numbers:
                yield start - position, numbers
            position = start + len(numbers)
            if not numbers:
                time.sleep(OOK_READ_PAUSE_S)
    except KeyboardInterrupt:
        pass


def cmd_ook_list(link: Link, args) -> None:
    if args.clear:
        ook_command(link, OOK_CLEAR)
        return
    if args.watch:
        ook_watch(link)
        return

    index = 0
    while (heard := ook_heard(link, index)) is not None:
        print(ook_text(heard))
        if heard["kind"] == OOK_KIND_UNKNOWN and index == 0:
            print("  times, us:", *ook_unknown(link))
        index += 1
    if index == 0:
        print("nothing heard")


def ook_watch(link: Link) -> None:
    last = ook_status(link)["generation"]
    try:
        while True:
            generation = ook_status(link)["generation"]
            heard = ook_heard(link, 0) if generation != last else None
            if heard:
                print(time.strftime("%H:%M:%S"), heard["text"], flush=True)
                if heard["kind"] == OOK_KIND_UNKNOWN:
                    print("  times, us:", *ook_unknown(link), flush=True)
            last = generation
            time.sleep(OOK_POLL_S)
    except KeyboardInterrupt:
        pass


def cmd_ook_status(link: Link, args) -> None:
    status = ook_status(link)
    print(f"noise {status['noise']}, carrier "
          f"{'on' if status['carrier'] else 'off'} at {status['level']}, "
          f"{status['devices']} devices, {status['times']} times read")


def cmd_ook_capture(link: Link, args) -> None:
    lost = count = 0
    ook_command(link, OOK_START)
    try:
        with wave.open(args.file, "wb") as out:
            out.setnchannels(1)
            out.setsampwidth(2)
            out.setframerate(OOK_RATE)
            for gap, samples in ook_stream(link, OOK_SAMPLES, 0,
                                           args.seconds):
                # Silence for what was lost keeps the time right
                out.writeframes(bytes(2 * gap)
                                + struct.pack(f"<{len(samples)}h", *samples))
                lost += gap
                count += gap + len(samples)
    finally:
        ook_command(link, OOK_STOP)
    print(f"{args.file}: {count / OOK_RATE:.1f} s, {lost} samples lost")


def cmd_ook_times(link: Link, args) -> None:
    lost = count = 0
    position = ook_status(link)["times"]
    with open(args.file, "w", encoding="ascii") as out:
        out.write("# on (+) and off (-) times, us\n")
        for gap, times in ook_stream(link, OOK_TIMES, position, args.seconds):
            if gap:
                out.write(f"# {gap} lost\n")
            out.writelines(f"{value}\n" for value in times)
            lost += gap
            count += len(times)
    print(f"{args.file}: {count} times, {lost} lost")


def cmd_channel(link: Link, args) -> None:
    if not 1 <= args.number <= 0xFFFF:
        raise LinkError("channels are numbered from 1")
    link.command(CMD_CHANNEL, struct.pack("<H", args.number - 1))


def cmd_save_channel(link: Link, args) -> None:
    name = args.name.encode("ascii", "replace")
    if len(name) > 16:
        raise LinkError("a channel name has up to 16 characters")
    resp = link.command(CMD_SAVE_CHANNEL,
                        bytes([SAVE_ZONE if args.zone else 0]) + name,
                        timeout=CODEPLUG_TIMEOUT_S, once=True)
    position, zoned = struct.unpack_from("<HB", resp)
    print(f"stored as channel {position + 1}")
    if args.zone and not zoned:
        raise LinkError("the zone did not take it: is it full?")


# -- Weather balloons -------------------------------------------------------------

SONDE_FORMAT = "<I8sHBBBiiihHHIH"
SONDE_FIELDS = ("age_ms", "serial", "frame", "flags", "satellites", "battery",
                "latitude", "longitude", "altitude", "climb", "speed",
                "heading", "distance", "bearing")
SONDE_FLAGS = ("position", "encrypted", "in_flight", "falling")
SONDE_MAKES = ("RS41", "DFM", "make 2", "make 3")  # Bits 4 and 5 of flags
SONDE_NO_DISTANCE = 0xFFFFFFFF
SONDE_POLL_S = 0.5  # A sonde sends every second


def parse_sonde(payload: bytes) -> dict:
    """SONDE response: docs/specs/radiosonde.md."""
    size = struct.calcsize(SONDE_FORMAT)
    if len(payload) < size:
        raise LinkError("short SONDE response")
    sonde = dict(zip(SONDE_FIELDS,
                     struct.unpack(SONDE_FORMAT, payload[:size])))
    serial = sonde["serial"].rstrip(b"\0")
    sonde["serial"] = serial.decode("ascii", errors="replace")
    for bit, name in enumerate(SONDE_FLAGS):
        sonde[name] = bool(sonde["flags"] & (1 << bit))
    sonde["make"] = SONDE_MAKES[(sonde["flags"] >> 4) & 3]
    if sonde["distance"] == SONDE_NO_DISTANCE:
        sonde["distance"] = sonde["bearing"] = None
    return sonde


def sonde_text(sonde: dict) -> str:
    parts = [f"{sonde['make']} {sonde['serial']}", f"frame {sonde['frame']}"]
    if sonde["position"]:
        parts += [f"{sonde['latitude'] / 1e6:.5f} "
                  f"{sonde['longitude'] / 1e6:.5f}",
                  f"{sonde['altitude']} m", f"{sonde['climb'] / 100:+.1f} m/s",
                  f"{sonde['speed'] * 0.036:.0f} km/h to "
                  f"{sonde['heading']} deg",
                  f"{sonde['satellites']} satellites"]
    else:
        parts.append("encrypted" if sonde["encrypted"] else "no position")
    if sonde["distance"] is not None:
        parts.append(f"{sonde['distance'] / 1000:.1f} km away at "
                     f"{sonde['bearing']} deg")
    if sonde["falling"]:
        parts.append("falling")
    if sonde["battery"]:
        parts.append(f"battery {sonde['battery'] / 10:.1f} V")
    parts += [f"{sonde['age_ms'] / 1000:.0f} s ago"]
    return ", ".join(parts)


def read_sonde(link: Link, index: int):
    """A sonde of the radio's list, None past its end."""
    try:
        return parse_sonde(link.command(CMD_SONDE, bytes([index])))
    except LinkError as err:
        if err.status == -ENOENT:
            return None
        if err.status == -EPERM:
            raise LinkError("the radio is not in the mode SONDE: "
                            "rtxctl.py mode sonde", err.status) from err
        raise


def cmd_sonde(link: Link, args) -> None:
    if not args.watch:
        index = 0
        while (sonde := read_sonde(link, index)) is not None:
            print(sonde_text(sonde))
            index += 1
        if index == 0:
            print("no sonde heard")
        return

    last = None
    try:
        while True:
            sonde = read_sonde(link, 0)
            if sonde and (sonde["serial"], sonde["frame"]) != last:
                last = (sonde["serial"], sonde["frame"])
                print(sonde_text(sonde), flush=True)
            time.sleep(SONDE_POLL_S)
    except KeyboardInterrupt:
        pass


# -- KISS TNC ---------------------------------------------------------------------
#
# AX.25 frames of the APRS mode as a KISS TNC for Direwolf, Xastir, APRSdroid
# and the like: docs/specs/kiss-tnc.md. Frames cross the host link as
# CMD_KISS SEND and EVT_KISS events; here they get KISS framing and go to a
# pseudo-terminal and TCP clients.

KISS_FEND = 0xC0
KISS_FESC = 0xDB
KISS_TFEND = 0xDC
KISS_TFESC = 0xDD
KISS_DATA_PORT0 = 0x00      # Command 0 (data), port 0
KISS_FRAME_MAX = 1024       # Longer: not KISS, dropped
KISS_TCP_PORT = 8001
KISS_WARN_S = 1.0


def kiss_escape(data: bytes) -> bytes:
    return data.replace(bytes([KISS_FESC]), bytes([KISS_FESC, KISS_TFESC])
                        ).replace(bytes([KISS_FEND]),
                                  bytes([KISS_FESC, KISS_TFEND]))


def kiss_frame(ax25: bytes, port: int = 0) -> bytes:
    """An AX.25 frame as a KISS data frame."""
    return (bytes([KISS_FEND, (port << 4) & 0xF0]) + kiss_escape(ax25)
            + bytes([KISS_FEND]))


class KissDecoder:
    """KISS frames from a byte stream: type byte first, unescaped, without
    the FENDs. A FESC followed by another byte keeps that byte."""

    def __init__(self) -> None:
        self.buf = bytearray()
        self.escaped = False
        self.overflow = False

    def feed(self, data: bytes) -> list[bytes]:
        frames = []
        for byte in data:
            if byte == KISS_FEND:
                if self.buf and not self.overflow:
                    frames.append(bytes(self.buf))
                self.buf.clear()
                self.escaped = self.overflow = False
            elif self.escaped:
                self.escaped = False
                self.buf.append({KISS_TFEND: KISS_FEND,
                                 KISS_TFESC: KISS_FESC}.get(byte, byte))
            elif byte == KISS_FESC:
                self.escaped = True
            else:
                self.buf.append(byte)
            if len(self.buf) > KISS_FRAME_MAX:
                self.buf.clear()
                self.overflow = True
        return frames


def kiss_data(frame: bytes) -> Optional[bytes]:
    """The AX.25 frame of a KISS data frame on port 0; None for the other
    commands (TXDELAY, P, SlotTime, TXtail, FullDuplex, SetHardware, Return,
    which the radio has no use for) and ports."""
    if len(frame) < 2 or frame[0] != KISS_DATA_PORT0:
        return None
    return frame[1:]


class KissClient:
    """A TCP client or the pseudo-terminal of the bridge."""

    def __init__(self, fileno: int, sock=None) -> None:
        self.fd = fileno
        self.sock = sock
        self.decoder = KissDecoder()

    def read(self) -> bytes:
        if self.sock is not None:
            return self.sock.recv(4096)
        return os.read(self.fd, 4096)

    def write(self, data: bytes) -> None:
        """Without waiting: a client that does not read loses frames."""
        if self.sock is not None:
            self.sock.send(data, socket.MSG_DONTWAIT)
        else:
            os.write(self.fd, data)

    def close(self) -> None:
        if self.sock is not None:
            self.sock.close()


def open_raw_pty(link_path: Optional[str] = None) -> tuple[int, int, str]:
    """A pseudo-terminal for a program: our end, its end, and its path."""
    import pty
    import tty

    master, slave = pty.openpty()
    tty.setraw(slave)  # No echo, no line editing
    os.set_blocking(master, False)
    name = os.ttyname(slave)
    if link_path:
        if os.path.islink(link_path):
            os.unlink(link_path)
        os.symlink(name, link_path)
    return master, slave, link_path or name


class KissBridge:
    """Translate between KISS clients and the radio's CMD_KISS."""

    def __init__(self, link, warn: Callable[[str], None] = None) -> None:
        self.link = link
        self.warn = warn or (lambda text: print(text, file=sys.stderr))
        self.clients: list[KissClient] = []
        self.listener = None
        self.pty: Optional[KissClient] = None
        self.pty_slave = -1
        self.pty_link: Optional[str] = None
        self.last_warning = -KISS_WARN_S
        self.sent = self.received = 0

    def open_tcp(self, host: str = "127.0.0.1",
                 port: int = KISS_TCP_PORT) -> int:
        self.listener = socket.socket()
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listener.bind((host, port))
        self.listener.listen(4)
        self.listener.setblocking(False)
        return self.listener.getsockname()[1]

    def open_pty(self, link_path: Optional[str] = None) -> str:
        master, self.pty_slave, name = open_raw_pty(link_path)
        self.pty = KissClient(master)
        self.pty_link = link_path
        return name

    def close(self) -> None:
        for client in self.clients:
            client.close()
        self.clients.clear()
        if self.listener is not None:
            self.listener.close()
            self.listener = None
        if self.pty is not None:
            os.close(self.pty.fd)
            os.close(self.pty_slave)
            self.pty = None
            if self.pty_link and os.path.islink(self.pty_link):
                os.unlink(self.pty_link)

    # From the clients

    def from_client(self, client: KissClient, data: bytes) -> None:
        for frame in client.decoder.feed(data):
            ax25 = kiss_data(frame)
            if ax25 is not None:
                self.send(ax25)

    def send(self, ax25: bytes) -> None:
        try:
            self.link.command(CMD_KISS, bytes([KISS_SEND]) + ax25)
            self.sent += 1
        except LinkError as err:
            now = time.monotonic()
            if now - self.last_warning >= KISS_WARN_S:
                self.last_warning = now
                hint = (" (kiss_tx off, not the APRS mode or TX disabled?)"
                        if err.status == -EPERM else "")
                self.warn(f"frame not sent: {err}{hint}")

    # To the clients

    def to_clients(self, ax25: bytes) -> None:
        data = kiss_frame(ax25)
        self.received += 1
        for client in list(self.clients) + ([self.pty] if self.pty else []):
            try:
                client.write(data)
            except BlockingIOError:
                pass
            except OSError:
                self.drop(client)

    def drop(self, client: KissClient) -> None:
        if client is self.pty:
            return
        if client in self.clients:
            self.clients.remove(client)
        client.close()

    def deliver_events(self) -> None:
        for event in next_events(self.link, 0):
            if event.type == EVT_KISS:
                self.to_clients(event.payload)

    def poll(self, timeout: float = 0.05) -> None:
        """One round: client input, new clients, frames from the radio."""
        readers = [c.fd for c in self.clients]
        if self.pty is not None:
            readers.append(self.pty.fd)
        if self.listener is not None:
            readers.append(self.listener.fileno())
        ready, _, _ = select.select(readers, [], [], timeout)
        for fd in ready:
            if self.listener is not None and fd == self.listener.fileno():
                sock, _ = self.listener.accept()
                sock.setblocking(False)
                self.clients.append(KissClient(sock.fileno(), sock))
                continue
            client = (self.pty if self.pty is not None and fd == self.pty.fd
                      else next((c for c in self.clients if c.fd == fd),
                                None))
            if client is None:
                continue
            try:
                data = client.read()
            except (BlockingIOError, InterruptedError):
                continue
            except OSError:
                data = b""
            if data:
                self.from_client(client, data)
            elif client is not self.pty:
                self.drop(client)
        self.deliver_events()


def parse_tcp(value: str) -> tuple[str, int]:
    """[HOST:]PORT"""
    host, _, port = value.rpartition(":")
    return host or "127.0.0.1", int(port)


def cmd_kiss(link: Link, args) -> None:
    want_pty = args.pty or args.pty_link is not None
    want_tcp = args.tcp
    if not want_pty and want_tcp is None:
        want_pty, want_tcp = True, str(KISS_TCP_PORT)
    bridge = KissBridge(link)
    try:
        if want_pty:
            print(f"KISS pty: {bridge.open_pty(args.pty_link)}")
        if want_tcp is not None:
            host, port = parse_tcp(want_tcp)
            print(f"KISS TCP: {host}:{bridge.open_tcp(host, port)}")
        sys.stdout.flush()
        if args.aprs:
            link.command(CMD_SET_MODE, bytes([MODES["aprs"]]))
            time.sleep(0.5)  # The UI applies it
        elif link.status()["mode"] != MODES["aprs"]:
            print("the radio is not in the APRS mode: no frames "
                  "(--aprs sets it)", file=sys.stderr)
        link.command(CMD_KISS, bytes([KISS_START]))
        flags = link.command(CMD_KISS, bytes([KISS_STATUS]))[0]
        if not flags & KISS_TX_ALLOWED:
            print("transmitting is off: needs the APRS mode, Settings > "
                  "APRS > KISS TX on and TX enabled; frames from the PC "
                  "are dropped", file=sys.stderr)
        print("KISS bridge running, ctrl-C to stop", file=sys.stderr)
        while True:
            bridge.poll()
    finally:
        bridge.close()
        try:
            link.command(CMD_KISS, bytes([KISS_STOP]))
        except (LinkError, OSError):
            pass


# -- MMDVM modem ----------------------------------------------------------------
#
# docs/specs/mmdvm.md, after the "MMDVM Specification" of 2015-09-22. The radio
# carries type and data of the frames, here they get start and length.

MMDVM_START = 0xE0
MMDVM_VERSION = 0x00
MMDVM_STATUS = 0x01
MMDVM_CONFIG = 0x02
MMDVM_MODE = 0x03
MMDVM_DSTAR_TYPES = (0x10, 0x11, 0x12, 0x13)
MMDVM_YSF_DATA = 0x20
MMDVM_YSF_END = 0x21
MMDVM_YSF_LOST = 0x22
MMDVM_ACK = 0x70
MMDVM_NAK = 0x7F
MMDVM_NAK_COMMAND = 1    # Invalid command
MMDVM_NAK_MODE = 2       # Wrong mode
MMDVM_NAK_DATA = 4       # Data incorrect
MMDVM_NAK_BUFFER = 5     # Not enough buffer space
MMDVM_CONFIG_BYTES = 6
MMDVM_MODES = {          # Radio mode: its bit, and its number as a state
    "dstar": (0x01, 1),
    "ysf": (0x04, 3),
}
MMDVM_DSTAR_UNIT = 13    # Bytes of a frame in the queue of the radio
MMDVM_YSF_UNIT = 121
MMDVM_NEW_CALL_S = 0.5   # After this without a frame it is another call


def mmdvm_frame(kind: int, data: bytes = b"") -> bytes:
    return bytes([MMDVM_START, len(data) + 3, kind]) + data


class MmdvmDecoder:
    """Bytes of the program to (type, data)."""

    def __init__(self) -> None:
        self.buf = bytearray()

    def feed(self, data: bytes) -> list[tuple[int, bytes]]:
        self.buf += data
        frames = []
        while self.buf:
            if self.buf[0] != MMDVM_START:
                del self.buf[0]
                continue
            if len(self.buf) < 2:
                break
            length = self.buf[1]
            if length < 3:
                del self.buf[0]
                continue
            if len(self.buf) < length:
                break
            frames.append((self.buf[2], bytes(self.buf[3:length])))
            del self.buf[:length]
        return frames


class MmdvmModem:
    """The radio as the modem of a hotspot program on a pseudo-terminal."""

    def __init__(self, link, clock: Callable[[], float] = time.monotonic
                 ) -> None:
        self.link = link
        self.clock = clock
        self.decoder = MmdvmDecoder()
        self.fd = self.slave = -1
        self.pty_link: Optional[str] = None
        self.state = 0         # Idle
        self.muted = False     # The program has enough of this call
        self.ysf_at = 0.0

    def open_pty(self, link_path: Optional[str] = None) -> str:
        self.fd, self.slave, name = open_raw_pty(link_path)
        self.pty_link = link_path
        return name

    def close(self) -> None:
        for fd in (self.fd, self.slave):
            if fd >= 0:
                os.close(fd)
        self.fd = self.slave = -1
        if self.pty_link and os.path.islink(self.pty_link):
            os.unlink(self.pty_link)

    def radio(self) -> tuple[int, Optional[str], int]:
        """Flags, name of the mode if it has one here, free bytes."""
        flags, mode, free = struct.unpack_from(
            "<BBH", self.link.command(CMD_HOTSPOT, bytes([HOTSPOT_STATUS])))
        name = next((n for n in MMDVM_MODES if MODES[n] == mode), None)
        return flags, name, free

    def nak(self, kind: int, reason: int) -> bytes:
        return mmdvm_frame(MMDVM_NAK, bytes([kind, reason]))

    def status(self) -> bytes:
        flags, mode, free = self.radio()
        enabled = MMDVM_MODES[mode][0] if mode else 0
        dstar = free // MMDVM_DSTAR_UNIT if mode == "dstar" else 0
        ysf = free // MMDVM_YSF_UNIT if mode == "ysf" else 0
        sending = 1 if flags & HOTSPOT_SENDING else 0
        return mmdvm_frame(MMDVM_STATUS, bytes([
            enabled, self.state, sending, dstar, 0, 0, ysf]))

    def set_config(self, data: bytes) -> bytes:
        if len(data) != MMDVM_CONFIG_BYTES:
            return self.nak(MMDVM_CONFIG, MMDVM_NAK_DATA)
        _, mode, _ = self.radio()
        if mode is None or not data[1] & MMDVM_MODES[mode][0]:
            return self.nak(MMDVM_CONFIG, MMDVM_NAK_DATA)
        return self.set_mode(MMDVM_CONFIG, data[3])

    def set_mode(self, kind: int, state: int) -> bytes:
        _, mode, _ = self.radio()
        if state != 0 and (mode is None or state != MMDVM_MODES[mode][1]):
            return self.nak(kind, MMDVM_NAK_MODE)
        self.state = state
        return mmdvm_frame(MMDVM_ACK, bytes([kind]))

    def send(self, kind: int, data: bytes) -> bytes:
        try:
            self.link.command(CMD_HOTSPOT,
                              bytes([HOTSPOT_SEND, kind]) + data)
        except LinkError as err:
            reasons = {-EPERM: MMDVM_NAK_MODE, -EBUSY: MMDVM_NAK_BUFFER}
            return self.nak(kind, reasons.get(err.status, MMDVM_NAK_DATA))
        self.state = MMDVM_MODES["ysf" if kind == MMDVM_YSF_DATA
                                 else "dstar"][1]
        return b""

    def answer(self, kind: int, data: bytes) -> bytes:
        """What the program gets for a frame of its own."""
        if kind == MMDVM_VERSION:
            return mmdvm_frame(kind, b"\x01OpenRTX")
        if kind == MMDVM_STATUS:
            return self.status()
        if kind == MMDVM_CONFIG:
            return self.set_config(data)
        if kind == MMDVM_MODE:
            if len(data) != 1:
                return self.nak(kind, MMDVM_NAK_DATA)
            return self.set_mode(kind, data[0])
        if kind in MMDVM_DSTAR_TYPES or kind == MMDVM_YSF_DATA:
            return self.send(kind, data)
        if kind == MMDVM_YSF_END:
            self.muted = True
            return b""
        return self.nak(kind, MMDVM_NAK_COMMAND)

    def received(self, payload: bytes) -> bytes:
        """What the program gets for a frame from the air."""
        kind = payload[0]
        if kind == MMDVM_YSF_DATA:
            now = self.clock()
            if now - self.ysf_at >= MMDVM_NEW_CALL_S:
                self.muted = False
            self.ysf_at = now
            if self.muted:
                return b""
        elif kind == MMDVM_YSF_LOST and self.muted:
            self.muted = False
            return b""
        return mmdvm_frame(kind, payload[1:])

    def write(self, data: bytes) -> None:
        try:
            if data:
                os.write(self.fd, data)
        except BlockingIOError:
            pass  # The program does not read

    def poll(self, timeout: float = 0.01) -> None:
        ready, _, _ = select.select([self.fd], [], [], timeout)
        if ready:
            for kind, data in self.decoder.feed(os.read(self.fd, 4096)):
                self.write(self.answer(kind, data))
        for event in next_events(self.link, 0):
            if event.type == EVT_HOTSPOT:
                self.write(self.received(event.payload))


def cmd_mmdvm(link: Link, args) -> None:
    modem = MmdvmModem(link)
    try:
        if args.mode:
            link.command(CMD_SET_MODE, bytes([MODES[args.mode]]))
            time.sleep(0.5)  # The UI applies it
        link.command(CMD_HOTSPOT, bytes([HOTSPOT_START]))
        flags, mode, _ = modem.radio()
        if mode is None:
            print("the radio is neither in System Fusion nor in D-STAR: "
                  "--mode sets it", file=sys.stderr)
        elif not flags & HOTSPOT_TX_ALLOWED:
            print("transmitting is off: needs Tools > More tools > Relay > "
                  "Hotspot TX on and TX enabled", file=sys.stderr)
        print(f"MMDVM modem: {modem.open_pty(args.pty_link)}")
        sys.stdout.flush()
        print("running, ctrl-C to stop", file=sys.stderr)
        while True:
            modem.poll()
    finally:
        modem.close()
        try:
            link.command(CMD_HOTSPOT, bytes([HOTSPOT_STOP]))
        except (LinkError, OSError):
            pass


def cmd_serve(_link, args) -> None:
    import rtxctl_serve
    rtxctl_serve.serve(args)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("-p", "--port", default=None,
                        help="serial port, or udp for a radio in USB Network "
                        f"mode (default: {DEFAULT_PORTS[0]} of the emulator, "
                        "then the radio by its name on USB, then "
                        f"{DEFAULT_PORTS[-1]})")
    parser.add_argument("--log", action="store_true",
                        help="print the radio's debug text to stderr")
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="check the link").set_defaults(func=cmd_ping)
    sub.add_parser("status", help="radio state").set_defaults(func=cmd_status)
    sub.add_parser("memory", help="heap use").set_defaults(func=cmd_memory)
    sub.add_parser("stacks", help="stack use of each thread"
                   ).set_defaults(func=cmd_stacks)
    sub.add_parser("dfu", help="restart into the bootloader, to flash"
                   ).set_defaults(func=cmd_dfu)
    sub.add_parser("crash", help="why the radio last restarted, and its trace"
                   ).set_defaults(func=cmd_crash)
    sub.add_parser("nvm", help="list the NVM areas").set_defaults(func=cmd_nvm)

    sub.add_parser("sstv-status", help="SSTV receiver: mode, VIS, rows"
                   ).set_defaults(func=cmd_sstv_status)
    p = sub.add_parser("sstv-save", help="save the received SSTV picture, "
                       "read back from the screen, as a PNG; or with --saved "
                       "pull pictures the radio saved")
    p.add_argument("file", help="PNG file; with --saved a .bmp is kept as "
                   "is, and with --saved all this is a directory")
    p.add_argument("--saved", metavar="NAME",
                   help=f"a picture of {SSTV_DIR}: its name, latest or all")
    p.add_argument("--wait", action="store_true",
                   help="wait for the picture being received to end")
    p.add_argument("--force", action="store_true",
                   help="save the screen even if the picture is not shown")
    p.add_argument("--height", type=int, default=128, help="screen height")
    p.set_defaults(func=cmd_sstv_save)
    p = sub.add_parser("sstv-send", help="send a picture over SSTV")
    p.add_argument("path", nargs="?", default="",
                   help="bitmap on the radio, e.g. /sstv/00001_x.bmp")
    p.add_argument("--file", help="local picture to upload and send")
    p.set_defaults(func=cmd_sstv_send)

    p = sub.add_parser("sstv-settings", help="show or set the SSTV settings")
    p.add_argument("--speaker", choices=["on", "off"],
                   help="received audio on the speaker")
    p.add_argument("--source", choices=["card", "screen"],
                   help="what SSTV transmits")
    p.add_argument("--save", choices=SSTV_SAVE_MODES,
                   help="save received pictures: full keeps only those with "
                   "nearly every row")
    p.add_argument("--keep", type=int, choices=SSTV_KEEPS,
                   help="pictures kept, the oldest removed")
    p.set_defaults(func=cmd_sstv_settings)
    sub.add_parser("sstv-list", help=f"saved SSTV pictures in {SSTV_DIR}, "
                   "newest first, and the saver's counters"
                   ).set_defaults(func=cmd_sstv_list)
    p = sub.add_parser("sstv-delete", help="remove saved SSTV pictures")
    p.add_argument("name", help="picture name, latest or all")
    p.set_defaults(func=cmd_sstv_delete)
    p = sub.add_parser("c6000", help="M17 and YSF through the HR_C6000 "
                       "modem, and the deviation settings")
    c6000 = p.add_subparsers(dest="op", required=True)
    c6000.add_parser("status", help="sessions and counters")
    c6000.add_parser("monitor", help="print the status at each session "
                     "change")
    q = c6000.add_parser("deviation", help="read or set the deviation "
                         "setting of a mode")
    q.add_argument("mode", choices=("m17", "ysf", "dmr"))
    q.add_argument("hz", nargs="?", help="outer deviation in Hz, or "
                   "'default'")
    q = c6000.add_parser("options", help="read or set the modem's debug "
                         "settings, as name=value: "
                         + ", ".join(C6000_OPTIONS))
    q.add_argument("set", nargs="*")
    p.set_defaults(func=cmd_c6000)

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

    p = sub.add_parser("voice", help="copy the voice prompts and the words "
                       "that read the help aloud to the radio")
    p.add_argument("--dir", default=Path(__file__).resolve().parent.parent,
                   help="directory of the files (default: the repository)")
    p.set_defaults(func=cmd_voice)

    p = sub.add_parser("rm", help="remove a file or an empty directory")
    p.add_argument("-r", "--recursive", action="store_true",
                   help="remove a directory and everything in it")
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

    p = sub.add_parser("config", help="the settings file, "
                       "/config/settings.ini")
    csub = p.add_subparsers(dest="op", required=True)
    q = csub.add_parser("pull", help="copy it to the PC")
    q.add_argument("file")
    q = csub.add_parser("push", help="copy a file to the radio and apply it")
    q.add_argument("file")
    csub.add_parser("reload", help="apply the file as it is on the radio")
    csub.add_parser("export", help="write the codeplug as CSV files in "
                    "/config (get them with 'get')")
    q = csub.add_parser("import", help="write the CSV files in /config "
                        "back to the codeplug (csv_merge decides what a "
                        "missing row does)")
    q.add_argument("files", nargs="*",
                   help="only these of channels, contacts and zones "
                   "(default: all three)")
    csub.add_parser("get", help="print it")
    q = csub.add_parser("set", help="change values and apply them: key=value "
                        "or section.key=value, e.g. ui.brightness=80")
    q.add_argument("pairs", nargs="+")
    p.set_defaults(func=cmd_config)

    p = sub.add_parser("profile", help="settings profiles: the settings under "
                       "a name, /config/profiles")
    psub = p.add_subparsers(dest="op", required=True)
    psub.add_parser("list", help="the profiles on the radio")
    q = psub.add_parser("save", help="save the present settings as a profile")
    q.add_argument("name")
    q = psub.add_parser("diff", help="what switching to it would change")
    q.add_argument("name")
    q = psub.add_parser("load", help="switch to it")
    q.add_argument("name")
    q.add_argument("--all", action="store_true", help="also what could make "
                   "the radio transmit or lifts a limit")
    q = psub.add_parser("rm", help="delete it")
    q.add_argument("name")
    p.set_defaults(func=cmd_profile)

    p = sub.add_parser("zone-place", help="places of the zones, "
                       "/config/zone_places.csv")
    zsub = p.add_subparsers(dest="op", required=True)
    zsub.add_parser("list", help="print them")
    q = zsub.add_parser("set", help="give a zone a place")
    q.add_argument("zone", help="its name in the codeplug")
    q.add_argument("lat", type=float, help="degrees, north positive")
    q.add_argument("lon", type=float, help="degrees, east positive")
    q.add_argument("radius", type=float, nargs="?", default=10.0,
                   help="km (default 10)")
    q = zsub.add_parser("rm", help="take it away")
    q.add_argument("zone")
    p.set_defaults(func=cmd_zone_place)

    p = sub.add_parser("shortcut", help="what the digits stand for, "
                       "/config/shortcuts.txt")
    ssub = p.add_subparsers(dest="op", required=True)
    ssub.add_parser("list", help="print them")
    q = ssub.add_parser("set", help="give a digit a shortcut: set 1 menu "
                        "Scope, set 2 setting theme")
    q.add_argument("digit", type=int, choices=range(10))
    q.add_argument("kind", choices=SHORTCUT_KINDS)
    q.add_argument("target")
    q = ssub.add_parser("clear", help="take it away")
    q.add_argument("digit", type=int, choices=range(10))
    p.set_defaults(func=cmd_shortcut)

    p = sub.add_parser("rec", help="the voice recorder, recordings in /rec")
    rsub = p.add_subparsers(dest="op", required=True)
    rsub.add_parser("status", help="what it does")
    q = rsub.add_parser("start", help="start a manual recording")
    q.add_argument("--mic", action="store_true",
                   help="a microphone memo, not the radio")
    rsub.add_parser("stop", help="end a recording, a playback or a send")
    rsub.add_parser("pause", help="pause or resume")
    q = rsub.add_parser("play", help="play a recording to the speaker")
    q.add_argument("name", help="in /rec, or an absolute path")
    q = rsub.add_parser("send", help="TRANSMIT a recording as it is: .c2 in "
                        "M17 and DMR2, .amb in DMR, .wav in FM")
    q.add_argument("name", help="in /rec, or an absolute path")
    rsub.add_parser("ls", help="list the recordings")
    q = rsub.add_parser("get", help="copy a recording to the PC")
    q.add_argument("name", help="in /rec, or an absolute path")
    q.add_argument("local", nargs="?", help="file on the PC (default: the "
                   "same name)")
    p.set_defaults(func=cmd_rec)

    p = sub.add_parser("kiss", help="KISS TNC for APRS programs: a pty and/or "
                       "a TCP port (default: both, port 8001)")
    p.add_argument("--pty", action="store_true",
                   help="open a pseudo-terminal, its path is printed")
    p.add_argument("--pty-link", metavar="PATH", default=None,
                   help="also make PATH a symlink to the pty (implies --pty)")
    p.add_argument("--tcp", nargs="?", const=str(KISS_TCP_PORT), default=None,
                   metavar="[HOST:]PORT",
                   help=f"listen on a TCP port (default {KISS_TCP_PORT}, "
                   "on 127.0.0.1)")
    p.add_argument("--aprs", action="store_true",
                   help="switch the radio to the APRS mode first")
    p.set_defaults(func=cmd_kiss)

    p = sub.add_parser("mmdvm", help="(TX) modem of a hotspot program, System "
                       "Fusion or D-STAR: a pty, its path is printed")
    p.add_argument("--pty-link", metavar="PATH", default=None,
                   help="also make PATH a symlink to the pty")
    p.add_argument("--mode", choices=sorted(MMDVM_MODES), default=None,
                   help="switch the radio to this mode first")
    p.set_defaults(func=cmd_mmdvm)

    p = sub.add_parser("fs-format", help="erase the file system and start "
                       "an empty one")
    p.add_argument("--yes", action="store_true",
                   help="confirm: every file is lost")
    p.add_argument("--backup", default=None,
                   help="a verified backup of the radio, needed while it has "
                   "no file system")
    p.set_defaults(func=cmd_fs_format)

    for name, helptext in (("userdb-build", "build the DMR user database "
                            "file from a CSV, on the PC"),
                           ("userdb-import", "build the DMR user database "
                            "from a CSV and copy it to the radio")):
        p = sub.add_parser(name, help=helptext)
        p.add_argument("csv", help="radioid.net user.csv, or any CSV with "
                       "RADIO_ID, CALLSIGN and FIRST_NAME columns")
        if name == "userdb-build":
            p.add_argument("out")
            p.set_defaults(func=cmd_userdb_build, offline=True)
        else:
            p.set_defaults(func=cmd_userdb_import)
        p.add_argument("--prefix", help="only IDs starting with these, "
                       "comma separated (e.g. 231,262)")
        p.add_argument("--limit", type=int, help="at most this many users")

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

    p = sub.add_parser("dmr-call", help="set whom PTT calls on this DMR "
                       "channel; without an ID its contact")
    p.add_argument("id", type=int, nargs="?", help="talkgroup or DMR ID")
    p.add_argument("--private", action="store_true",
                   help="a private call to that ID")
    p.set_defaults(func=cmd_dmr_call)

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

    p = sub.add_parser("scope", help="band scope: get, start [MHz], stop, "
                       "set, listen [MHz], read, watch")
    p.add_argument("op", nargs="?", default="get",
                   choices=("get", "start", "stop", "set", "listen", "read",
                            "watch"))
    p.add_argument("mhz", nargs="?",
                   help="start: centre (default the channel); listen: "
                   "frequency (none: sweep again)")
    p.add_argument("--step", type=float,
                   choices=[f / 1e3 for f in SCOPE_STEPS_HZ],
                   help="set: step, kHz")
    p.add_argument("--bins", type=int, choices=SCOPE_BINS,
                   help="set: bins in a sweep")
    p.add_argument("--waterfall", choices=("on", "off"), help="set")
    p.add_argument("--wrap", choices=("stop", "wrap"),
                   help="set: at the band edges stop, or wrap to the other "
                   "band")
    p.add_argument("--settle", type=int, choices=SCOPE_SETTLE_US,
                   help="set: settle time after a retune, us")
    p.add_argument("--first", choices=("drop", "keep"),
                   help="set: the first RSSI reading after a retune")
    p.add_argument("--decay", choices=SCOPE_DECAYS,
                   help="set: peak fall per sweep, dB, or hold")
    p.add_argument("--top", type=int, choices=SCOPE_TOPS,
                   help="set: level of a full bar, dBm")
    p.add_argument("--period", type=int,
                   help="watch: ms between sweeps sent (radio default 200)")
    p.set_defaults(func=cmd_scope)

    p = sub.add_parser("fox", help="fox hunt: get, start, stop, reset, set, "
                       "watch")
    p.add_argument("op", nargs="?", default="get",
                   choices=("get", "start", "stop", "reset", "set", "watch"))
    p.add_argument("--beep", choices=("on", "off"), help="set")
    p.add_argument("--pitch", choices=FOX_PITCHES, help="set: range, Hz")
    p.add_argument("--volume", choices=FOX_VOLUMES,
                   help="set: beep at the speaker volume, or fixed, %%")
    p.add_argument("--top", type=int, choices=FOX_TOPS,
                   help="set: level of the highest pitch, dBm")
    p.add_argument("--beep-period", type=int, choices=FOX_PERIODS,
                   help="set: ms from one beep to the next")
    p.add_argument("--period", type=int,
                   help="watch: ms between states sent (radio default 600)")
    p.set_defaults(func=cmd_fox)

    p = sub.add_parser("events", help="event log: info, read, heard, clear, "
                       "on, off, watch")
    p.add_argument("op", nargs="?", default="read",
                   choices=("info", "read", "heard", "clear", "on", "off",
                            "watch"))
    p.add_argument("--first", type=int, default=0,
                   help="read: records to skip, 0 for the newest")
    p.add_argument("--count", type=int, default=20,
                   help="read: records wanted")
    p.set_defaults(func=cmd_events)

    p = sub.add_parser("net-control", help="stations checked in to the net on "
                       "the radio, with those that went quiet")
    p.add_argument("--quiet", type=int, default=30, metavar="MINUTES",
                   help="not heard for so long is quiet (default 30)")
    p.set_defaults(func=cmd_net_control)

    p = sub.add_parser("shift", help="repeater shift and TX status: get, "
                       "set, settings, tx")
    p.add_argument("op", nargs="?", default="get",
                   choices=("get", "set", "settings", "tx"))
    p.add_argument("--direction", choices=SHIFT_DIRECTIONS, default="simplex",
                   help="set")
    p.add_argument("--offset", type=float,
                   help="set: MHz, the band's usual offset if left out")
    p.add_argument("--region", type=int, choices=(1, 2, 3),
                   help="settings: IARU region")
    p.add_argument("--auto", choices=("on", "off"),
                   help="settings: TX shift from the band plan")
    p.set_defaults(func=cmd_shift)

    p = sub.add_parser("m17x", help="M17 extras: status, bert, bert-clear, "
                       "link, unlink, info, echo, dest, settings")
    p.add_argument("op", nargs="?", default="status",
                   choices=("status", "bert", "bert-clear") + M17_COMMANDS
                   + ("dest", "settings"))
    p.add_argument("text", nargs="?", help="dest: callsign, empty to clear")
    p.add_argument("--mode", choices=M17_BERT_MODES, default="rx",
                   help="bert")
    p.add_argument("--when", choices=M17_WHEN, default="setting",
                   help="commands: on the next PTT, now, or as the setting")
    p.add_argument("--reflector", help="link: reflector name, e.g. M17-USA")
    p.add_argument("--module", help="link: module letter")
    p.add_argument("--send", choices=("ptt", "now"), help="settings")
    p.add_argument("--length", type=int, choices=M17_CMD_LENGTHS_MS,
                   help="settings: ms of a command sent at once")
    p.add_argument("--busy", type=int, choices=M17_BUSY_WAITS_S,
                   help="settings: longest wait for a free channel, s")
    p.set_defaults(func=cmd_m17x)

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
    q = scan.add_parser("list", help="show or write the scan lists, which a "
                        "channel names by number")
    q.add_argument("number", nargs="?", type=int, help="list, from 1")
    q.add_argument("channels", nargs="*",
                   help="its channel numbers, from 1, or none")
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

    p = sub.add_parser("bandwidth", help="set the channel bandwidth")
    p.add_argument("khz", choices=("12.5", "25"))
    p.set_defaults(func=cmd_bandwidth)

    p = sub.add_parser("ptt", help="transmit for some seconds, FM or DMR: "
                       "the PC holds the PTT, the radio releases it 2 s "
                       "after the link stops")
    p.add_argument("seconds", type=float)
    p.set_defaults(func=cmd_ptt)

    p = sub.add_parser("power", help="set the TX power, in mW")
    p.add_argument("mw", type=int)
    p.set_defaults(func=cmd_power)

    p = sub.add_parser("key", help="press keys: 0-9 star hash enter esc up "
                       "down left right moni f1-f6 volup voldown")
    p.add_argument("keys", nargs="+")
    p.add_argument("--long", action="store_true", help="long press")
    p.set_defaults(func=cmd_key)

    p = sub.add_parser("screenshot", help="save what the display shows")
    p.add_argument("file", help="PNG file")
    p.set_defaults(func=cmd_screenshot)

    p = sub.add_parser("sms", help="send a DMR text message")
    p.add_argument("dst", type=int)
    p.add_argument("text")
    p.add_argument("-f", "--format", choices=DMR_FORMATS, default="tms",
                   help="message format: tms (Motorola, default), standard "
                   "(AnyTone DMR Standard), etsi, hytera, defined")
    p.set_defaults(func=cmd_sms)

    p = sub.add_parser("rtty", help="send an RTTY text message")
    p.add_argument("id", type=int, help="station ID, 16777215 for everybody")
    p.add_argument("text")
    p.set_defaults(func=cmd_rtty)

    p = sub.add_parser("aprs", help="send an APRS message")
    p.add_argument("addressee", help="callsign, with -SSID if any")
    p.add_argument("text")
    p.set_defaults(func=cmd_aprs)

    p = sub.add_parser("pocsag", help="send a POCSAG page")
    p.add_argument("ric", type=int)
    p.add_argument("text")
    p.set_defaults(func=cmd_pocsag)

    p = sub.add_parser("m17", help="send an M17 text message")
    p.add_argument("callsign", help="destination; ALL for a broadcast")
    p.add_argument("text")
    p.set_defaults(func=cmd_m17)

    p = sub.add_parser("mesh", help="send a mesh message, over M17")
    p.add_argument("id", help="DMR ID of the station, or its callsign, which "
                   "the radio looks up in its contacts and user database; "
                   "16777215 for everybody")
    p.add_argument("text")
    p.set_defaults(func=cmd_mesh)

    for name, helptext in (
            ("cw", "send text in Morse (the radio's CW settings)"),
            ("hell", "send text in Hellschreiber, for fldigi or a waterfall"),
            ("dtmf", "send DTMF digits: 0-9 * # A-D"),
            ("selcall", "call a station by its 5-tone ID, in the standard "
                        "of the setting selcall_std")):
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
            add_data_options(p)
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

    p = sub.add_parser("xfer-send", help="the radio sends a file of its own "
                       "file system to another radio (it transmits)")
    p.add_argument("dst", type=int, help="DMR ID of the receiving radio")
    p.add_argument("path", help="file on the radio, e.g. /share/Zone.zone.csv")
    p.add_argument("--group", action="store_true",
                   help="dst is a talkgroup: to all its radios, none answers")
    p.add_argument("--spare", type=int, default=50, metavar="PERCENT",
                   help="with --group: how much more to send, 1 to 100")
    p.add_argument("--wait", action="store_true", help="wait for the end")
    p.set_defaults(func=cmd_xfer_send)

    sub.add_parser("xfer-status", help="state of the radio's file transfer"
                   ).set_defaults(func=cmd_xfer_status)
    sub.add_parser("xfer-cancel", help="cancel the radio's file transfer"
                   ).set_defaults(func=cmd_xfer_cancel)

    sub.add_parser("net", help="all IP addresses of the radio and its PC, and "
                   "which services answer where").set_defaults(func=cmd_net)

    p = sub.add_parser("nc", help="connect the radio to another station by "
                       "radio, standard input and output to it (it transmits). "
                       "With -p udp the PC connects itself, over USB Network")
    p.add_argument("host", help="DMR ID, address or name")
    p.add_argument("net_port", metavar="port", type=int, help="1 to 65535")
    p.add_argument("--udp", action="store_true", help="a datagram per line")
    p.add_argument("--shell", action="store_true",
                   help="log in to the command line of another radio with its "
                   "network password, which is not sent")
    p.add_argument("--wait", type=float, default=60, metavar="S",
                   help="after the end of the input: quiet time before it "
                   "closes (60)")
    p.set_defaults(func=cmd_nc)

    p = sub.add_parser("zone-export", help="write a zone and its channels to "
                       "a CSV file in /share on the radio")
    p.add_argument("zone", type=int, help="zone number, from 1")
    p.set_defaults(func=cmd_zone_export)

    p = sub.add_parser("zone-import", help="import a zone CSV file of the "
                       "radio into its codeplug")
    p.add_argument("path", help="file on the radio, e.g. /inbox/A.zone.csv")
    p.set_defaults(func=cmd_zone_import)

    p = sub.add_parser("tun", help="IP over DMR or M17 on a TUN interface (root): "
                       "transmits the PC's packets to 12.x addresses")
    p.add_argument("--name", default="dmr0")
    p.add_argument("--queue", type=int, default=8,
                   help="packets queued for the air before dropping")
    p.add_argument("--group", type=int, action="append", default=[],
                   metavar="ID", help="send packets for 12.ID to talkgroup "
                   "ID (repeatable); others go to single radios")
    p.add_argument("--rx-only", action="store_true",
                   help="never transmit")
    p.add_argument("--wait", type=float, default=10, metavar="S",
                   help="longest wait for a quiet channel, then the packet "
                   "is dropped; 0 sends at once")
    add_data_options(p)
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

    p = sub.add_parser("serve", help="serve the companion app "
                       "(scripts/companion/) and bridge it to the radio")
    p.add_argument("--http-port", type=int, default=8080)
    p.add_argument("--host", default="127.0.0.1",
                   help="address to listen on (default: this PC only)")
    p.add_argument("--app", action="store_true",
                   help="open an app window (pywebview, or a Chromium "
                   "browser in --app mode)")
    p.add_argument("--open", action="store_true",
                   help="open the default browser")
    p.set_defaults(func=cmd_serve, offline=True)

    p = sub.add_parser("run", help="run a command file: rtxctl commands, "
                       "DELAY, LOOP, IF, ECHO, STOP")
    p.add_argument("file")
    p.add_argument("--keep-going", action="store_true",
                   help="report a failed command and go on")
    p.set_defaults(func=cmd_run)

    p = sub.add_parser("script", help="scripts that run on the radio itself, "
                       "in the background and without a PC")
    script = p.add_subparsers(dest="op", required=True)
    script.add_parser("ls", help="list them and their state")
    q = script.add_parser("put", help="copy a script to the radio and check "
                          "it")
    q.add_argument("file")
    q.add_argument("name", nargs="?", help="name on the radio")
    q = script.add_parser("run", help="copy, start and follow the output; "
                          "ctrl-C stops the script")
    q.add_argument("file")
    for op, text in (("check", "compile it without running it"),
                     ("start", "start it; it runs on without the PC"),
                     ("log", "print its log file"),
                     ("rm", "delete it")):
        q = script.add_parser(op, help=text)
        q.add_argument("name")
    q = script.add_parser("stop", help="stop one, or all")
    q.add_argument("name", nargs="?")
    script.add_parser("output", help="print what ECHO writes, ctrl-C ends")
    q = script.add_parser("autostart", help="start it at power-on; the "
                          "setting script_boot switches them all")
    q.add_argument("name")
    q.add_argument("state", choices=["on", "off"])
    script.add_parser("clear", help="start at power-on again after a crash")
    p.set_defaults(func=cmd_script)

    p = sub.add_parser("demo-install", help="copy the demo to the radio: "
                       "scripts, web pages and samples")
    p.add_argument("--force", action="store_true",
                   help="write also over files that are yours or were changed")
    p.add_argument("--dry-run", action="store_true",
                   help="only tell what it would write")
    p.set_defaults(func=cmd_demo_install)
    p = sub.add_parser("demo-settings", help="switch on what the web pages of "
                       "the demo need, or put the old values back; asks for a "
                       "network password if there is none")
    p.add_argument("state", choices=["on", "off"])
    p.set_defaults(func=cmd_demo_settings)
    sub.add_parser("demo-remove", help="take the demo away: its unchanged "
                   "files and its settings").set_defaults(func=cmd_demo_remove)

    p = sub.add_parser("channel", help="tune a channel of the memory, by its "
                       "number (of the bank in use)")
    p.add_argument("number", type=int)
    p.set_defaults(func=cmd_channel)

    p = sub.add_parser("save-channel", help="store what is tuned now as a "
                       "new channel")
    p.add_argument("name", nargs="?", default="",
                   help="its name; without one the radio proposes it")
    p.add_argument("--zone", action="store_true",
                   help="also put it at the end of the zone in use")
    p.set_defaults(func=cmd_save_channel)

    p = sub.add_parser("sonde", help="weather balloons heard in the mode "
                       "sonde")
    p.add_argument("--watch", action="store_true",
                   help="print each frame as it comes, ctrl-C ends")
    p.set_defaults(func=cmd_sonde)

    p = sub.add_parser("ook", help="remotes and sensors heard in the mode ook")
    ook = p.add_subparsers(dest="ook_op", required=True)
    p = ook.add_parser("list", help="devices heard, the last first")
    p.add_argument("--watch", action="store_true",
                   help="print each message as it comes, ctrl-C ends")
    p.add_argument("--clear", action="store_true", help="forget them")
    p.set_defaults(func=cmd_ook_list)
    p = ook.add_parser("status", help="noise and carrier as the radio sees "
                       "them")
    p.set_defaults(func=cmd_ook_status)
    for name, func, text in (
            ("capture", cmd_ook_capture, "store the receiver's samples, to be "
             "read again with ook_replay_tool"),
            ("times", cmd_ook_times, "store the on and off times")):
        p = ook.add_parser(name, help=text)
        p.add_argument("file", help="WAV" if name == "capture" else "text")
        p.add_argument("--seconds", type=float, default=10.0)
        p.set_defaults(func=func)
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

    # nc over the network needs no session with the radio, only a socket
    if getattr(args, "offline", False) or \
            (args.command == "nc" and is_udp_port(args.port)):
        try:
            args.func(None, args)
        except LinkError as err:
            print(f"Error: {err}", file=sys.stderr)
            return 1
        except KeyboardInterrupt:
            pass
        return 0

    try:
        link = Link(args.port or default_port(), log)
    except LinkError as err:
        print(f"Error: {err}", file=sys.stderr)
        return 1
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
