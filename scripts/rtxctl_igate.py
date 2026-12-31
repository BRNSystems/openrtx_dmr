#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""APRS iGate: pass what the radio hears on to the internet, one way only.

The radio is in the APRS mode, the PC gets its frames over the host link and
sends them to a server of APRS-IS. Nothing goes the other way: this program
never makes the radio transmit. Rules and sources: docs/specs/aprs-igate.md.
Python standard library only.

    rtxctl_igate.py                 # shows what it would send, no connection
    rtxctl_igate.py --server HOST --callsign CALL-10 --passcode NNNNN

The passcode can be in the variable OPENRTX_APRS_PASSCODE instead, where the
list of processes does not show it.
"""

from __future__ import annotations

import argparse
import os
import re
import select
import socket
import sys
import time
from typing import NamedTuple, Optional

import rtxctl

APRS_IS_PORT = 14580
SOFTWARE = "OpenRTX-iGate 1.0"
PASSCODE_VARIABLE = "OPENRTX_APRS_PASSCODE"
LINE_MAX = 510         # Without the CR and LF
ADDRESS_BYTES = 7
ADDRESSES_MAX = 10     # Destination, source, eight digipeaters
UI_FRAME = b"\x03\xf0"  # Control and PID of an APRS frame
REPEAT_S = 30.0        # The same packet again, by way of a digipeater
RETRY_S = (10, 30, 60, 120, 300)  # Between tries to connect
SILENCE_S = 120.0      # Servers send a comment more often than this
CONNECT_S = 15.0
POLL_S = 0.1

CALLSIGN = re.compile(r"[A-Z0-9]{3,6}(-([1-9]|1[0-5]))?")
KEEP_OFF = ("TCPIP", "TCPXX", "NOGATE", "RFONLY")


class Packet(NamedTuple):
    source: str
    destination: str
    path: list[str]    # With a * behind the last digipeater that sent it
    info: bytes

    def line(self, extra: str = "") -> bytes:
        header = ",".join([self.destination, *self.path])
        return f"{self.source}>{header}{extra}:".encode("ascii") + self.info


def decode_address(data: bytes) -> tuple[str, bool]:
    """Callsign with SSID, and the bit "has been repeated"."""
    call = "".join(chr(b >> 1) for b in data[:6]).rstrip()
    if not call.isascii() or not call.isalnum():
        raise ValueError("bad address")
    ssid = (data[6] >> 1) & 0x0F
    return f"{call}-{ssid}" if ssid else call, bool(data[6] & 0x80)


def decode_frame(ax25: bytes) -> Packet:
    """An AX.25 UI frame without flags and checksum; ValueError if it is
    none."""
    addresses = []
    end = False
    pos = 0
    while not end:
        field = ax25[pos:pos + ADDRESS_BYTES]
        if len(field) < ADDRESS_BYTES or len(addresses) == ADDRESSES_MAX:
            raise ValueError("bad address field")
        addresses.append(decode_address(field))
        end = bool(field[6] & 0x01)
        pos += ADDRESS_BYTES
    if len(addresses) < 2 or ax25[pos:pos + 2] != UI_FRAME:
        raise ValueError("no APRS frame")

    path = [call for call, _ in addresses[2:]]
    used = [i for i, (_, repeated) in enumerate(addresses[2:]) if repeated]
    if used:
        path[used[-1]] += "*"
    return Packet(addresses[1][0], addresses[0][0], path, ax25[pos + 2:])


def parse_third_party(info: bytes) -> Packet:
    """The packet inside a third-party packet, whose first byte is }."""
    header, colon, inner = info[1:].partition(b":")
    match = re.fullmatch(rb"([\w-]{1,9})>([\w-]{1,9})((?:,[\w*-]{1,10})*)",
                         header)
    if not colon or match is None:
        raise ValueError("bad third-party packet")
    path = match[3].decode("ascii").split(",")[1:]
    return Packet(match[1].decode("ascii"), match[2].decode("ascii"), path,
                  inner)


def refusal(packet: Packet) -> Optional[str]:
    """Why a packet stays off the internet, None if it does not."""
    for name in packet.path:
        if name.rstrip("*").upper() in KEEP_OFF:
            return name.rstrip("*").upper()
    if packet.info[:1] == b"?":
        return "query"
    if not packet.info.strip():
        return "empty"
    return None


class Gate:
    """Decides what goes out, and how it is written."""

    def __init__(self, callsign: str) -> None:
        self.callsign = callsign
        self.seen: dict[tuple, float] = {}

    def convert(self, ax25: bytes, now: float) -> tuple[Optional[bytes], str]:
        """The line for the server and "", or None and the reason."""
        try:
            packet = decode_frame(ax25)
            while packet.info[:1] == b"}":
                why = refusal(packet)
                if why:
                    return None, why
                packet = parse_third_party(packet.info)
        except ValueError as err:
            return None, str(err)

        # One line is one packet: nothing behind its end may become another
        packet = packet._replace(info=re.split(rb"[\r\n\0]", packet.info)[0])
        why = refusal(packet)
        if why:
            return None, why

        self.seen = {k: t for k, t in self.seen.items() if now - t < REPEAT_S}
        key = (packet.source, packet.destination, packet.info)
        if key in self.seen:
            return None, "repeat"
        self.seen[key] = now

        line = packet.line(f",qAO,{self.callsign}")
        if len(line) > LINE_MAX:
            return None, "too long"
        return line, ""


class LoginRefused(Exception):
    pass


class Server:
    """The connection to APRS-IS, made again when it breaks."""

    def __init__(self, host: str, port: int, callsign: str,
                 passcode: str) -> None:
        self.address = (host, port)
        self.login = f"user {callsign} pass {passcode} vers {SOFTWARE}\r\n"
        self.sock: Optional[socket.socket] = None
        self.buf = b""
        self.verified = False
        self.tries = 0
        self.next_try = 0.0
        self.last_heard = 0.0

    def close(self) -> None:
        if self.sock is not None:
            self.sock.close()
        self.sock = None
        self.verified = False

    def lost(self, why: str, now: float) -> None:
        self.close()
        wait = RETRY_S[min(self.tries, len(RETRY_S) - 1)]
        self.tries += 1
        self.next_try = now + wait
        print(f"server: {why}, again in {wait} s", file=sys.stderr)

    def poll(self, now: float) -> None:
        """Connect if it is time, and read what the server says."""
        if self.sock is None:
            if now < self.next_try:
                return
            try:
                self.sock = socket.create_connection(self.address, CONNECT_S)
                self.sock.sendall(self.login.encode("ascii"))
            except OSError as err:
                self.lost(str(err), now)
                return
            self.buf = b""
            self.last_heard = now

        try:
            while select.select([self.sock], [], [], 0)[0]:
                data = self.sock.recv(4096)
                if not data:
                    self.lost("closed", now)
                    return
                self.last_heard = now
                self.take(data)
        except OSError as err:
            self.lost(str(err), now)
            return
        if now - self.last_heard > SILENCE_S:
            self.lost("silent", now)

    def take(self, data: bytes) -> None:
        """Only the answer to the login matters; the rest is dropped."""
        *lines, rest = (self.buf + data).split(b"\n")
        self.buf = rest[-LINE_MAX:]
        for line in lines:
            text = line.decode("ascii", "replace").strip()
            if not text.startswith("# logresp"):
                continue
            words = re.split(r"[\s,]+", text.lower())
            if "unverified" in words or "verified" not in words:
                raise LoginRefused("the server does not accept the callsign "
                                   "and the passcode")
            self.verified = True
            self.tries = 0
            print("server: logged in", file=sys.stderr)

    def send(self, line: bytes, now: float) -> bool:
        if self.sock is None or not self.verified:
            return False  # A late position is worse than none
        try:
            self.sock.sendall(line + b"\r\n")
        except OSError as err:
            self.lost(str(err), now)
            return False
        return True


def show(line: bytes) -> str:
    return "".join(c if c.isprintable() else "."
                   for c in line.decode("utf-8", "replace"))


def run(link, gate: Gate, server: Optional[Server], quiet: bool) -> None:
    """Until ctrl-C."""
    while True:
        now = time.monotonic()
        if server is not None:
            server.poll(now)
        for event in rtxctl.next_events(link, POLL_S):
            if event.type != rtxctl.EVT_KISS:
                continue
            line, why = gate.convert(event.payload, now)
            if line is None:
                note = f"not sent ({why})"
            elif server is None:
                note = "would send"
            else:
                note = "sent" if server.send(line, now) else "no connection"
            if not quiet:
                text = show(line) if line is not None else ""
                print(f"{time.strftime('%H:%M:%S')} {note}: {text}".rstrip(
                    ": "), flush=True)


def start_radio(link, set_mode: bool) -> None:
    if set_mode:
        link.command(rtxctl.CMD_SET_MODE, bytes([rtxctl.MODES["aprs"]]))
        time.sleep(0.5)  # The UI applies it
    elif link.status()["mode"] != rtxctl.MODES["aprs"]:
        print("the radio is not in the APRS mode: no frames (--aprs sets it)",
              file=sys.stderr)
    link.command(rtxctl.CMD_KISS, bytes([rtxctl.KISS_START]))


def parse_server(value: str) -> tuple[str, int]:
    """HOST[:PORT]"""
    host, _, port = value.partition(":")
    number = int(port) if port else APRS_IS_PORT
    if not host or not 0 < number < 65536:
        raise ValueError(value)
    return host, number


def make_server(args) -> Optional[Server]:
    """The connection asked for; None for a dry run. ValueError when
    something of it is missing or wrong."""
    given = {"--server": args.server, "--callsign": args.callsign,
             "--passcode": args.passcode}
    if args.callsign and not CALLSIGN.fullmatch(args.callsign):
        raise ValueError(f"{args.callsign}: not a callsign")
    if args.dry_run or not args.server:
        return None
    missing = [name for name, value in given.items() if not value]
    if missing:
        raise ValueError(f"{' and '.join(missing)} missing: without a server "
                         "nothing is sent, that is the dry run")
    if not re.fullmatch(r"\d{1,5}", args.passcode):
        raise ValueError("the passcode is a number; -1 only receives, and "
                         "an iGate sends")
    host, port = parse_server(args.server)
    return Server(host, port, args.callsign, args.passcode)


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Pass APRS packets heard by the radio on to APRS-IS. "
        "Never transmits.")
    parser.add_argument("-p", "--port", help="serial port of the radio, or "
                        "udp for USB Network (default: as rtxctl.py)")
    parser.add_argument("--server", metavar="HOST[:PORT]",
                        help="server of APRS-IS (port: "
                        f"{APRS_IS_PORT}); without one it is a dry run")
    parser.add_argument("--callsign", type=str.upper,
                        help="your own callsign, with an SSID such as -10")
    parser.add_argument("--passcode",
                        default=os.environ.get(PASSCODE_VARIABLE, ""),
                        help="your APRS-IS passcode, better in the variable "
                        f"{PASSCODE_VARIABLE}")
    parser.add_argument("--dry-run", action="store_true",
                        help="show what would be sent, never connect")
    parser.add_argument("--aprs", action="store_true",
                        help="set the radio to the APRS mode")
    parser.add_argument("-q", "--quiet", action="store_true",
                        help="do not print the packets")
    args = parser.parse_args(argv)

    try:
        server = make_server(args)
    except ValueError as err:
        print(f"Error: {err}", file=sys.stderr)
        return 2

    link = None
    started = False
    try:
        link = rtxctl.Link(args.port or rtxctl.default_port())
        start_radio(link, args.aprs)
        started = True
        print("dry run, no connection" if server is None else
              f"to {server.address[0]}:{server.address[1]} as "
              f"{args.callsign}", "- ctrl-C to stop", file=sys.stderr)
        run(link, Gate(args.callsign or "N0CALL"), server, args.quiet)
    except (rtxctl.LinkError, LoginRefused, OSError) as err:
        print(f"Error: {err}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        pass
    finally:
        if server is not None:
            server.close()
        if link is not None:
            if started:
                try:
                    link.command(rtxctl.CMD_KISS, bytes([rtxctl.KISS_STOP]))
                except (rtxctl.LinkError, OSError):
                    pass
            link.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
