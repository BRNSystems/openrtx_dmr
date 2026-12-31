#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Answer the network protocol of rigctld, for programs that control radios.

Logging programs, satellite trackers and digital mode programs talk to a
rigctld on TCP port 4532; this program takes its place and passes the commands
on to the radio over the host link (rtxctl.py). Written from the manual page
rigctld(1), see docs/specs/rigctld.md. Python standard library only.

    rtxctl_rigctld.py
    rtxctl_rigctld.py -p udp --allow-ptt
"""

from __future__ import annotations

import argparse
import math
import socketserver
import struct
import sys
import threading
import time
from typing import Callable, NamedTuple, Optional

import rtxctl

RIGCTLD_PORT = 4532
VFOS = ("VFOA", "VFOB")
CURRENT_VFO = ("currVFO", "VFO")
FM, PACKET = "FM", "PKTFM"
NARROW_HZ, WIDE_HZ = 12500, 25000
S9_DBM = -93  # Above 30 MHz, IARU Region 1 Technical Recommendation R.1
APPLY_S = 0.6     # For the radio to take a setting over
PTT_START_S = 1.5  # For the radio to start transmitting
LINE_MAX = 1024

# Error numbers, negative in RPRT (enum rig_errcode_e of the API manual)
E_INVALID, E_NOT_IMPLEMENTED, E_TIMEOUT, E_IO = 1, 4, 5, 6
E_REJECTED, E_NOT_AVAILABLE, E_BAD_VFO = 9, 11, 16

# Bits of the API manual for the state
MODE_BITS = 0x0020 | 0x1000   # FM, PKTFM
VFO_BITS = 0x0001 | 0x0002    # VFO A, VFO B
LEVEL_STRENGTH = 1 << 30
BANDS = ((136_000_000, 174_000_000), (400_000_000, 480_000_000))
TX_MW = (50, 10_000)


class RigError(Exception):
    def __init__(self, code: int) -> None:
        super().__init__(f"RPRT -{code}")
        self.code = code


def rig_error(err: Exception) -> int:
    """Error number of rigctld for an error of the host link."""
    status = -getattr(err, "status", 0)
    if status in (rtxctl.EPERM, rtxctl.EACCES, rtxctl.EBUSY):
        return E_REJECTED
    if status == rtxctl.ENOTSUP:
        return E_NOT_AVAILABLE
    if status:
        return E_INVALID
    return E_TIMEOUT if isinstance(err, rtxctl.LinkError) else E_IO


def number(text: str) -> float:
    try:
        value = float(text)
    except ValueError:
        raise RigError(E_INVALID) from None
    if not math.isfinite(value):
        raise RigError(E_INVALID)
    return value


def hertz(text: str, st: dict) -> int:
    """Frequency to tune to for one a program asks for: programs see what the
    radio shows, also with a converter offset."""
    value = round(number(text)) - st["converter"]
    if not 0 < value <= 0xFFFFFFFF:
        raise RigError(E_INVALID)
    return value


class Rig:
    """The radio as rigctld shows one. Used by all clients: the caller holds
    the lock."""

    def __init__(self, link, allow_ptt: bool = False,
                 tx_limit_s: float = 180,
                 warn: Optional[Callable[[str], None]] = None) -> None:
        self.link = link
        self.allow_ptt = allow_ptt
        self.tx_limit_s = tx_limit_s
        self.warn = warn or (lambda text: print(text, file=sys.stderr))
        self.lock = threading.RLock()
        self.split = False      # Asked for by a program
        self.ptt_owner = None   # The client that keyed the radio
        self.ptt_since = 0.0

    def wait(self, ready: Callable[[dict], bool], timeout: float) -> bool:
        """The radio takes a setting over a little later than it answers."""
        end = time.monotonic() + timeout
        while not ready(self.link.status()):
            if time.monotonic() >= end:
                return False
            time.sleep(0.03)
        return True

    # Frequency and split

    def tune(self, rx: int, tx: int) -> None:
        self.link.command(rtxctl.CMD_SET_FREQ, struct.pack("<II", rx, tx))
        self.wait(lambda st: (st["rx"], st["tx"]) == (rx, tx), APPLY_S)

    def get_freq(self) -> list:
        st = self.link.status()
        return [st["rx"] + st["converter"]]

    def set_freq(self, freq: str) -> None:
        st = self.link.status()
        rx = hertz(freq, st)
        self.tune(rx, st["tx"] if self.split else rx)

    def get_split_freq(self) -> list:
        st = self.link.status()
        return [st["tx"] + st["converter"]]

    def set_split_freq(self, freq: str) -> None:
        st = self.link.status()
        self.tune(st["rx"], hertz(freq, st))
        self.split = True

    def get_split_vfo(self) -> list:
        st = self.link.status()
        split = self.split or (st["rx"] != st["tx"])
        return [int(split), VFOS[1] if split else VFOS[0]]

    def set_split_vfo(self, split: str, vfo: str) -> None:
        if split not in ("0", "1"):
            raise RigError(E_INVALID)
        if vfo not in VFOS + CURRENT_VFO + ("None", "TX", "Sub", "Main"):
            raise RigError(E_BAD_VFO)
        st = self.link.status()
        if (split == "0") and (st["rx"] != st["tx"]):
            self.tune(st["rx"], st["rx"])
        self.split = split == "1"

    # Mode

    def get_mode(self) -> list:
        st = self.link.status()
        return [FM if st["mode"] == rtxctl.MODES["fm"] else PACKET,
                WIDE_HZ if st["bandwidth"] else NARROW_HZ]

    def set_mode(self, mode: str, passband: str) -> None:
        if mode not in (FM, PACKET):
            raise RigError(E_INVALID)
        width = number(passband)
        now = self.link.status()["mode"]
        fm, aprs = rtxctl.MODES["fm"], rtxctl.MODES["aprs"]
        # A digital mode chosen on the radio is what PKTFM stands for
        wanted = fm if mode == FM else (aprs if now == fm else now)
        if wanted != now:
            self.link.command(rtxctl.CMD_SET_MODE, bytes([wanted]))
            self.wait(lambda st: st["mode"] == wanted, APPLY_S)
        if width > 0:  # 0 is the usual one of the mode, -1 no change
            wide = int(width > NARROW_HZ)
            if self.link.status()["bandwidth"] != wide:
                self.link.command(rtxctl.CMD_SET_BANDWIDTH, bytes([wide]))
                self.wait(lambda st: st["bandwidth"] == wide, APPLY_S)

    def set_split_mode(self, mode: str, passband: str) -> None:
        """The radio transmits in the mode it receives in."""
        now, width = self.get_mode()
        asked = number(passband)
        if (mode != now) or ((asked > 0)
                             and ((asked > NARROW_HZ) != (width > NARROW_HZ))):
            raise RigError(E_REJECTED)

    def get_split_freq_mode(self) -> list:
        return self.get_split_freq() + self.get_mode()

    def set_split_freq_mode(self, freq: str, mode: str,
                            passband: str) -> None:
        self.set_split_mode(mode, passband)
        self.set_split_freq(freq)

    # VFO: the sides A and B of the radio

    def side(self) -> int:
        try:
            st = self.link.command(rtxctl.CMD_DUAL_WATCH,
                                   bytes([rtxctl.DUAL_STATUS]))
        except rtxctl.LinkError as err:
            if err.status != -rtxctl.ENOTSUP:
                raise
            return 0  # A radio with one side
        return st[0] & 1

    def get_vfo(self) -> list:
        return [VFOS[self.side()]]

    def set_vfo(self, vfo: str) -> None:
        if vfo in CURRENT_VFO:
            return
        if vfo not in VFOS:
            raise RigError(E_BAD_VFO)
        side = VFOS.index(vfo)
        if self.side() == side:
            return
        self.link.command(rtxctl.CMD_DUAL_WATCH,
                          bytes([rtxctl.DUAL_SELECT, side]))
        end = time.monotonic() + APPLY_S
        while self.side() != side:
            if time.monotonic() >= end:  # Not on a main screen
                raise RigError(E_REJECTED)
            time.sleep(0.03)
        self.split = False

    # Signal

    def get_level(self, level: str) -> list:
        if level != "STRENGTH":
            raise RigError(E_INVALID)
        return [self.link.status()["rssi"] - S9_DBM]

    def get_dcd(self) -> list:
        st = self.link.status()
        if "squelch" not in st:
            raise RigError(E_NOT_AVAILABLE)
        return [int(st["rssi"] >= st["squelch"])]

    # PTT

    def get_ptt(self) -> list:
        return [int(self.link.status()["op"] == 2)]

    def set_ptt(self, ptt: str, client=None) -> None:
        if ptt not in ("0", "1", "2", "3"):
            raise RigError(E_INVALID)
        if ptt == "0":
            self.release_ptt()
            return
        if not self.allow_ptt:
            self.warn("PTT refused: start with --allow-ptt to transmit")
            raise RigError(E_REJECTED)
        self.ptt_owner, self.ptt_since = client or self, time.monotonic()
        try:
            self.link.command(rtxctl.CMD_PTT, b"\x01")
            started = self.wait(lambda st: st["op"] == 2, PTT_START_S)
        except (rtxctl.LinkError, OSError):
            self.release_ptt(quiet=True)
            raise
        if not started:
            # The radio's own locks decide: TX disabled, busy channel, ...
            self.release_ptt()
            self.warn("the radio does not transmit: TX disabled, channel "
                      "busy, or a mode without PTT")
            raise RigError(E_REJECTED)

    def release_ptt(self, quiet: bool = False) -> None:
        self.ptt_owner = None
        try:
            self.link.command(rtxctl.CMD_PTT, b"\x00")
        except (rtxctl.LinkError, OSError):  # It lets go by itself
            if not quiet:
                raise

    def client_gone(self, client) -> None:
        with self.lock:
            if self.ptt_owner is client:
                self.release_ptt(quiet=True)

    def keep_ptt(self) -> None:
        """Every second while keyed; without it the radio lets go."""
        with self.lock:
            if self.ptt_owner is None:
                return
            if time.monotonic() - self.ptt_since >= self.tx_limit_s:
                self.warn(f"PTT released after {self.tx_limit_s:g} s")
                self.release_ptt(quiet=True)
                return
            try:
                self.link.command(rtxctl.CMD_PTT, b"\x01")
            except (rtxctl.LinkError, OSError):
                self.release_ptt(quiet=True)

    # Facts

    def get_info(self) -> list:
        name = self.link.command(rtxctl.CMD_PING)[3:13]
        return ["OpenRTX " + name.rstrip(b"\0").decode("ascii", "replace")]

    def dump_state(self) -> list:
        """What the radio can do: version 0 of the layout, without the
        key=value lines of version 1."""
        offset = self.link.status()["converter"]

        def ranges(low_mw: int, high_mw: int) -> list:
            return [f"{low + offset} {high + offset} {MODE_BITS:#x} "
                    f"{low_mw} {high_mw} {VFO_BITS:#x} 0x1"
                    for low, high in BANDS]

        end = "0 0 0 0 0 0 0"
        return ["0", "2", "0", *ranges(-1, -1), end, *ranges(*TX_MW), end,
                f"{MODE_BITS:#x} 1", "0 0",         # Tuning step
                f"{MODE_BITS:#x} {WIDE_HZ}",        # Passbands
                f"{MODE_BITS:#x} {NARROW_HZ}", "0 0",
                "0", "0", "0", "0",     # RIT, XIT, IF shift, announcements
                "0", "0",               # Preamplifiers, attenuators
                "0x0", "0x0",           # Functions to get, to set
                f"{LEVEL_STRENGTH:#x}", "0x0",  # Levels
                "0x0", "0x0"]           # Parameters


class Command(NamedTuple):
    name: str
    args: int
    run: Optional[Callable]     # None: known, but not on this radio
    labels: tuple = ()          # Of the values in an extended response


COMMANDS = {
    "F": Command("set_freq", 1, Rig.set_freq),
    "f": Command("get_freq", 0, Rig.get_freq, ("Frequency",)),
    "M": Command("set_mode", 2, Rig.set_mode),
    "m": Command("get_mode", 0, Rig.get_mode, ("Mode", "Passband")),
    "V": Command("set_vfo", 1, Rig.set_vfo),
    "v": Command("get_vfo", 0, Rig.get_vfo, ("VFO",)),
    "T": Command("set_ptt", 1, Rig.set_ptt),
    "t": Command("get_ptt", 0, Rig.get_ptt, ("PTT",)),
    "S": Command("set_split_vfo", 2, Rig.set_split_vfo),
    "s": Command("get_split_vfo", 0, Rig.get_split_vfo,
                 ("Split", "TX VFO")),
    "I": Command("set_split_freq", 1, Rig.set_split_freq),
    "i": Command("get_split_freq", 0, Rig.get_split_freq, ("TX Frequency",)),
    "X": Command("set_split_mode", 2, Rig.set_split_mode),
    "x": Command("get_split_mode", 0, Rig.get_mode,
                 ("TX Mode", "TX Passband")),
    "K": Command("set_split_freq_mode", 3, Rig.set_split_freq_mode),
    "k": Command("get_split_freq_mode", 0, Rig.get_split_freq_mode,
                 ("TX Frequency", "TX Mode", "TX Passband")),
    "l": Command("get_level", 1, Rig.get_level, ("",)),
    "_": Command("get_info", 0, Rig.get_info, ("Info",)),
    "\x8b": Command("get_dcd", 0, Rig.get_dcd, ("DCD",)),
    "\x88": Command("get_powerstat", 0, lambda rig: [1], ("Power Status",)),
    "dump_state": Command("dump_state", 0, Rig.dump_state),
    "chk_vfo": Command("chk_vfo", 0, lambda rig: [0], ("ChkVFO",)),
    "get_lock_mode": Command("get_lock_mode", 0, lambda rig: [0],
                             ("Locked",)),
}
for _short, _name in {
        "J": "set_rit", "j": "get_rit", "Z": "set_xit", "z": "get_xit",
        "N": "set_ts", "n": "get_ts", "Y": "set_ant", "y": "get_ant",
        "R": "set_rptr_shift", "r": "get_rptr_shift",
        "O": "set_rptr_offs", "o": "get_rptr_offs",
        "C": "set_ctcss_tone", "c": "get_ctcss_tone",
        "D": "set_dcs_code", "d": "get_dcs_code",
        "L": "set_level", "U": "set_func", "u": "get_func",
        "P": "set_parm", "p": "get_parm", "B": "set_bank",
        "E": "set_mem", "e": "get_mem", "G": "vfo_op", "g": "scan",
        "H": "set_channel", "h": "get_channel", "A": "set_trn",
        "a": "get_trn", "*": "reset", "b": "send_morse", "w": "send_cmd",
        "W": "send_cmd_rx", "1": "dump_caps", "2": "power2mW",
        "3": "dump_conf", "4": "mW2power", "\x87": "set_powerstat",
        "set_vfo_opt": "set_vfo_opt", "set_lock_mode": "set_lock_mode",
}.items():
    COMMANDS[_short] = Command(_name, -1, None)
BY_NAME = {c.name: c for c in COMMANDS.values()}
# The value lists of `M ?` and the like
CHOICES = {"set_mode": f"{FM} {PACKET}", "set_split_mode": f"{FM} {PACKET}",
           "set_vfo": " ".join(VFOS), "get_level": "STRENGTH"}
# They end without RPRT in both forms: programs read a known count of lines
NO_REPORT = ("chk_vfo", "dump_state")


def parse(line: str) -> tuple[Optional[str], Optional[Command], list[str]]:
    """Separator of an extended response, command and arguments."""
    separator = None
    if line and not line[0].isalnum() and line[0].isascii() \
            and (line[0] not in "\\?_#*"):
        separator, line = ("\n" if line[0] == "+" else line[0]), line[1:]
    line = line.lstrip()
    if line.startswith("\\"):
        name, *args = line[1:].split() or [""]
        return separator, BY_NAME.get(name), args
    return separator, COMMANDS.get(line[:1]), line[1:].split()


def execute(rig: Rig, line: str, client=None) -> str:
    """The answer to one line of a program."""
    separator, command, args = parse(line)
    values, code = [], 0
    try:
        if command is None:
            raise RigError(E_INVALID)
        if args == ["?"] and command.name in CHOICES:
            return CHOICES[command.name] + "\n"
        if command.run is None:
            raise RigError(E_NOT_AVAILABLE)
        if len(args) != command.args:
            raise RigError(E_INVALID)
        with rig.lock:
            if command.run is Rig.set_ptt:
                rig.set_ptt(args[0], client)
            else:
                values = command.run(rig, *args) or []
    except RigError as err:
        code = err.code
    except (rtxctl.LinkError, OSError) as err:
        rig.warn(f"{command.name}: {err}")
        code = rig_error(err)

    report = f"RPRT {-code}"
    if separator is None:
        if code or not values:
            return report + "\n"
        return "".join(f"{v}\n" for v in values)
    if command is None:
        return report + "\n"
    labels = command.labels or ("",) * len(values)
    fields = [f"{name}: {v}" if name else str(v)
              for name, v in zip(labels, values)]
    if (code == 0) and (command.name in NO_REPORT):
        return "\n".join(fields) + "\n"
    head = f"{command.name}:" + "".join(f" {a}" for a in args)
    return separator.join([head, *fields, report]) + "\n"


class Client(socketserver.StreamRequestHandler):
    def handle(self) -> None:
        rig = self.server.rig
        try:
            while True:
                data = self.rfile.readline(LINE_MAX + 1)
                if not data.endswith(b"\n"):  # Gone, or no such program
                    return
                line = data.decode("latin-1").strip()
                if not line or line.startswith("#"):
                    continue
                if line in ("q", "Q", "\\quit"):
                    self.wfile.write(b"RPRT 0\n")
                    return
                self.wfile.write(execute(rig, line, self).encode())
        except OSError:
            pass
        finally:
            rig.client_gone(self)


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def __init__(self, address: tuple[str, int], rig: Rig) -> None:
        self.rig = rig
        self.last_keep = 0.0
        super().__init__(address, Client)

    def service_actions(self) -> None:
        """Called by serve_forever() at least every poll interval."""
        now = time.monotonic()
        if now - self.last_keep >= rtxctl.PTT_KEEPALIVE_S / 2:
            self.last_keep = now
            self.rig.keep_ptt()
        if getattr(self.rig.link, "lost", ""):
            raise rtxctl.LinkError(f"the radio is gone: {self.rig.link.lost}")


def serve(link, args) -> None:
    host, port = rtxctl.parse_tcp(args.listen)
    rig = Rig(link, args.allow_ptt, args.tx_limit)
    with Server((host, port), rig) as server:
        print(f"rigctld protocol on {host}:{server.server_address[1]}, PTT "
              f"{'allowed' if args.allow_ptt else 'refused'}; ctrl-C to stop",
              file=sys.stderr)
        try:
            server.serve_forever(poll_interval=0.2)
        finally:
            with rig.lock:
                if rig.ptt_owner is not None:
                    rig.release_ptt(quiet=True)


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Control the radio from programs that use rigctld.")
    parser.add_argument("-p", "--port", help="serial port of the radio, or "
                        "udp for USB Network (default: as rtxctl.py)")
    parser.add_argument("-l", "--listen", default=str(RIGCTLD_PORT),
                        metavar="[HOST:]PORT",
                        help="where programs connect (default: "
                        f"127.0.0.1:{RIGCTLD_PORT}, this PC only; there is "
                        "no password)")
    parser.add_argument("--allow-ptt", action="store_true",
                        help="let the programs transmit; the radio's own TX "
                        "locks stay in force")
    parser.add_argument("--tx-limit", type=float, default=180, metavar="S",
                        help="longest transmission (default: 180 s)")
    args = parser.parse_args(argv)

    link = None
    try:
        link = rtxctl.Link(args.port or rtxctl.default_port())
        serve(link, args)
    except (rtxctl.LinkError, OSError) as err:
        print(f"Error: {err}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        pass
    finally:
        if link is not None:
            link.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
