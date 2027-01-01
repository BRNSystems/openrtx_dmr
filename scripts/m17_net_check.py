#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Try the M17 test network: pages of a radio, by radio, without a radio.

  scripts/m17_net_check.py [--cnr DB] [--confirmed] [--shell]
                           [build_linux/m17_net_tool]

Two virtual radios on a simulated channel (m17_air.py): one with its pages,
one with USB Network for this PC. In a user and network namespace of its own:
no root, and the network of the PC is not touched. Needs unshare, ip, ping,
curl and NumPy. --shell opens a shell in there instead of the checks.
"""

import argparse
import os
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RADIO = (1234567, "12.18.214.135")  # ID and the address 12.ID
PC = (1234568, "12.18.214.136")
PASSWORD = "correct horse"
IN_NAMESPACE = "M17_NET_CHECK"


def ready(process):
    """Wait for its line, then let the rest go to its log."""
    for line in process.stdout:
        if line.startswith(b"Ready"):
            return
        if line.startswith(b"Error"):
            break
    sys.exit(f"Error: {process.args[0]} did not start")


def start(log, *command):
    process = subprocess.Popen([str(c) for c in command], cwd=log.parent,
                               stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT)
    ready(process)
    subprocess.Popen(["cat"], stdin=process.stdout, stdout=log.open("wb"))
    return process


def curl(path, *args):
    begin = time.monotonic()
    out = subprocess.run(
        ["curl", "-s", "-m", "40", "-w", "\n%{http_code}", *args,
         f"http://{RADIO[1]}{path}"], stdout=subprocess.PIPE, check=False)
    body, _, status = out.stdout.rpartition(b"\n")
    # curl fails if less came than Content-Length says
    whole = out.returncode == 0
    return int(status) if whole else 0, body, time.monotonic() - begin


def run_checks():
    failed = 0

    def report(good, text):
        nonlocal failed
        failed += not good
        print("OK  " if good else "FAIL", text, flush=True)

    out = subprocess.run(["ping", "-c", "4", "-i", "3", "-W", "6", RADIO[1]],
                         stdout=subprocess.PIPE, check=False).stdout.decode()
    report(" 0% packet loss" in out, "ping: " + out.strip().split("\n")[-1])
    login = ("--digest", "-u", f"me:{PASSWORD}")
    for path, args, wanted, text in (
            ("/radio/status.json", (), 200, b'"rx_hz":433500000'),
            ("/radio/", (), 200, b"<!DOCTYPE html>"),
            ("/radio/files/", (), 401, b""),
            ("/radio/files/", login, 200, b"<!DOCTYPE html>"),
            ("/nothing", login, 404, b"")):
        status, body, seconds = curl(path, *args)
        report(status == wanted and text in body,
               f"{path}{' with login' * bool(args)}: {status}, {len(body)} "
               f"bytes in {seconds:.0f} s")
    return failed


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--cnr", type=float, default=25)
    parser.add_argument("--confirmed", action="store_true")
    parser.add_argument("--shell", action="store_true")
    parser.add_argument("tool", nargs="?",
                        default=ROOT / "build_linux/m17_net_tool")
    args = parser.parse_args()
    if IN_NAMESPACE not in os.environ:
        os.environ[IN_NAMESPACE] = "1"
        os.execvp("unshare", ["unshare", "-Urn", sys.executable, __file__,
                              *sys.argv[1:]])

    tool = Path(args.tool).resolve()
    # Ended from outside, it still ends the others and removes its files
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))
    subprocess.run(["ip", "link", "set", "lo", "up"], check=True)
    running = []
    with tempfile.TemporaryDirectory() as name:
        logs = Path(name)
        for state in ("radio", "pc"):
            (logs / state).mkdir()
        try:
            running.append(start(logs / "air.log", sys.executable,
                                 ROOT / "scripts/m17_air.py", "sim", "--cnr",
                                 args.cnr))
            running.append(start(logs / "radio.log", tool, "-s",
                                 logs / "radio", "-i", RADIO[0], "-c",
                                 "RADIO", "-S", "-w", PASSWORD))
            running.append(start(logs / "pc.log", tool, "-s", logs / "pc",
                                 "-i", PC[0], "-c", "PC", "-t", "radio0",
                                 *(["-C"] * args.confirmed)))
            for command in (f"addr add {PC[1]}/8 dev radio0",
                            "link set radio0 mtu 500 up"):
                subprocess.run(["ip", *command.split()], check=True)
            time.sleep(1)
            if args.shell:
                print(f"The radio is http://{RADIO[1]}/, logs are in {logs}")
                subprocess.run([os.environ.get("SHELL", "/bin/sh")],
                               check=False)
                return 0
            failed = run_checks()
            died = [p.args[0] for p in running if p.poll() is not None]
            if died:
                print("FAIL ended by themselves:", *died)
            if failed or died:
                for log in logs.glob("*.log"):
                    print(f"-- {log.name}")
                    print(log.read_text(errors="replace")[-3000:])
            return 1 if failed or died else 0
        finally:
            for process in reversed(running):
                process.terminate()
                process.wait()


if __name__ == "__main__":
    sys.exit(main())
