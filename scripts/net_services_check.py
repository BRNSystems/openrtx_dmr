#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Try the network services of the radio with the TCP stack of Linux and curl.

  scripts/net_services_check.py [--air|--private|--own] [build_linux/net_tap_tool]

Runs net_tap_tool, the code of USB Network on a TAP device, in a user and
network namespace of its own: no root, no radio, and the network of the PC is
not touched. Needs unshare, ip, ping and curl.

With --air the radio is at the other end of a simulated channel with 200 bytes
a second, as in DMR, that loses 5 % of the packets. That takes some minutes.

With --private or --own the PC has other addresses than 12.x, as with the
setting Addresses.
"""

import contextlib
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RADIO = "10.184.255.1"
PC = "10.184.55.92"
BASE = f"http://{RADIO}"
# Of the setting Addresses: radio, PC, prefix and what the tool is told
ADDRESSES = {
    "--id": ("12.255.255.1", "12.35.55.92", 8, "id"),
    "--own": ("44.1.2.254", "44.1.2.3", 24, "44.1.2.3/24"),
}
PASSWORD = "correct horse"
SMALL = 40000  # Bytes: each lost packet costs a second or more
BIG = bytes((i * 7919 >> 5) & 0xFF for i in range(300000))
IN_NAMESPACE = "NET_SERVICES_CHECK"


def curl(path, *args, login=True):
    """Status and body of a request."""
    command = ["curl", "-s", "-m", "120", "-w", "\n%{http_code}", *args]
    if login:
        command += ["--digest", "-u", f"me:{PASSWORD}"]
    out = subprocess.run(command + [BASE + path], stdout=subprocess.PIPE,
                         check=False).stdout
    body, _, status = out.rpartition(b"\n")
    return int(status), body


def receive(sock):
    data = b""
    while chunk := sock.recv(4096):
        data += chunk
    return data


def tcp(port, timeout=20):
    return socket.create_connection((RADIO, port), timeout=timeout)


def udp(port, data):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.settimeout(2)
        sock.connect((RADIO, port))
        sock.send(data)
        return sock.recv(2000)


def check_ping():
    subprocess.run(["ping", "-c", "3", "-i", "0.2", "-W", "2", RADIO],
                   check=True, stdout=subprocess.DEVNULL)


def check_closed_ports():
    for port in (22, 443, 8080):
        try:
            tcp(port).close()
            raise AssertionError(f"port {port} is open")
        except ConnectionRefusedError:
            pass
    try:
        udp(9999, b"x")
        raise AssertionError("no ICMP error")
    except ConnectionRefusedError:
        pass


def check_small_services():
    assert udp(7, b"hello") == b"hello"
    assert udp(13, b"").endswith(b" UTC\r\n")
    assert len(udp(123, b"\x1b" + bytes(47))) == 48
    with tcp(13) as sock:
        assert receive(sock).endswith(b" UTC\r\n")
    data = BIG[:50000]
    with tcp(7) as sock:
        sender = threading.Thread(
            target=lambda: (sock.sendall(data), sock.shutdown(socket.SHUT_WR)))
        sender.start()
        assert receive(sock) == data
        sender.join()


def check_status():
    status, body = curl("/radio/status.json", login=False)
    assert status == 200 and b'"rx_hz":433500000' in body, body
    status, body = curl("/radio/", login=False)
    assert status == 200 and b"433.50000" in body
    assert curl("/radio/files/", login=False)[0] == 401
    assert curl("/radio/", "-H", "Host: evil.example", login=False)[0] == 421


def check_files():
    start = time.monotonic()
    status, body = curl("/radio/recordings/big.wav")
    speed = len(BIG) / 1024 / (time.monotonic() - start)
    assert status == 200 and body == BIG, (status, len(body))
    print(f"    {speed:.0f} KiB/s here; on the radio USB and flash decide")
    assert curl("/radio/files/sys/settings.bin")[0] == 404
    assert curl("/radio/files/config/settings.ini")[0] == 404
    assert curl("/radio/files/../sys/settings.bin", "--path-as-is")[0] == 404


def check_pages():
    for page in ("messages", "calls", "log", "contacts", "channels", "scripts/",
                 "recordings/", "pictures/", "files/", "board", "config",
                 "chat", "aprs", "pager", "sensors", "balloons", "warnings",
                 "signal", "satellites", "own", "games", "about"):
        status, body = curl("/radio/" + page)
        assert status == 200 and body.startswith(b"<!DOCTYPE"), page
    status, body = curl("/table.rtx?of=7")
    assert status == 200 and b"10 x 7 = 70" in body, body


def check_change():
    page = curl("/radio/config")[1].decode()  # All of it is text
    token = re.search(r'name="t" value="(\w+)"', page).group(1)
    form = f"t={token}&c=freq&v=145.500&w=145.600"
    assert curl("/radio/config", "-d", form, login=False)[0] == 401
    assert curl("/radio/config", "-d", form, "-H",
                "Origin: http://evil.example")[0] == 403
    assert curl("/radio/config", "-d", form)[0] == 303
    assert b'"rx_hz":145500000' in curl("/radio/status.json")[1]


def form_token(page):
    return re.search(r'name="t" value="(\w+)"', page[1].decode()).group(1)


def check_board():
    token = form_token(curl("/radio/board", login=False))
    form = f"t={token}&name=guest&text=<b>x</b>"
    assert curl("/radio/board", "-d", form, "-H",
                "Origin: http://evil.example", login=False)[0] == 403
    assert curl("/radio/board", "-d", form, login=False)[0] == 303
    page = curl("/radio/board", login=False)[1]
    assert b"&#60;b&#62;x&#60;/b&#62;" in page and b"Delete" not in page
    page = curl("/radio/board?l=1")[1].decode()
    number = re.search(r'name="d" value="(\d+)"', page).group(1)
    form = f"d={number}&t="
    assert curl("/radio/board", "-d", form + token, login=False)[0] == 403
    token = form_token(curl("/radio/board?l=1"))
    assert curl("/radio/board?l=1", "-d", form + token)[0] == 303
    assert b"&#60;b" not in curl("/radio/board", login=False)[1]


def check_chat():
    """Some on the page and one on port 87, all at once."""
    people = 12
    results = []

    def visitor(number):
        known, lines, head, name = 0, [], "", f"guest{number}"
        token = form_token(curl(f"/radio/chat?a={name}", login=False))
        sent = False
        end = time.monotonic() + 40
        while (len(lines) < people + 1) and (time.monotonic() < end):
            path = f"/radio/chat.txt?a={name}&n={known}"
            args = [] if sent else ["-L", "-d", f"t={token}&x=I am {number}"]
            status, body = curl(path, *args, login=False)
            if status == 200:
                sent = True
                head, *new = body.decode().splitlines()
                known = int(head.split()[0])
                lines += [line for line in new if line.startswith("<")]
            time.sleep(0.3)
        results.append((lines, head))

    with tcp(87) as sock:
        sock.sendall(b"anna\n")
        threads = [threading.Thread(target=visitor, args=(i,))
                   for i in range(people)]
        for thread in threads:
            thread.start()
        time.sleep(3)
        sock.sendall(b"hello from port 87\n")
        for thread in threads:
            thread.join()
        sock.shutdown(socket.SHUT_WR)
        heard = receive(sock).decode()
    wanted = sorted([f"<guest{i}> I am {i}" for i in range(people)]
                    + ["<anna> hello from port 87"])
    for lines, head in results:
        assert sorted(lines) == wanted, (sorted(lines), wanted)
        assert " anna " in head, head
    assert len(results) == people
    for i in range(people):
        assert f"<guest{i}> I am {i}" in heard, heard


def check_parallel():
    results = []
    threads = [threading.Thread(
        target=lambda: results.append(curl("/radio/config")[0]))
               for _ in range(8)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    assert results == [200] * 8, results


def check_hostlink():
    env = {**os.environ, "OPENRTX_PASSWORD": PASSWORD}
    command = [sys.executable, str(ROOT / "scripts/rtxctl.py"), "-p",
               f"udp:{RADIO}"]
    out = subprocess.run([*command, "status"], env=env, check=True,
                         stdout=subprocess.PIPE).stdout
    # Without an rtx thread there is no frequency
    assert b"squelch" in out, out
    env["OPENRTX_PASSWORD"] = "wrong password"
    out = subprocess.run([*command, "status"], env=env, check=False,
                         stderr=subprocess.PIPE, stdout=subprocess.PIPE)
    assert out.returncode != 0


def run_checks():
    failed = 0
    for name, check in list(globals().items()):
        if not name.startswith("check_"):
            continue
        try:
            check()
            print(f"OK   {name[6:]}")
        except Exception as error:  # pylint: disable=broad-except
            failed += 1
            print(f"FAIL {name[6:]}: {error!r:.300}")
    return failed


def add_loss(percent):
    subprocess.run(["tc", "qdisc", "add", "dev", "radio0", "root", "netem",
                    "loss", f"{percent}%"], check=True,
                   stderr=subprocess.DEVNULL)


AIR_RADIO = "12.35.55.92"  # The ID the tool has
AIR_PC = "12.35.55.93"


def air_curl(path, *args):
    """Status, bytes and seconds of a request by radio."""
    out = subprocess.run(
        ["curl", "-s", "-m", "600", "-o", "/dev/null", "-w",
         "%{http_code} %{size_header} %{size_download} %{time_total}", *args,
         f"http://{AIR_RADIO}{path}"], stdout=subprocess.PIPE, check=False)
    status, header, body, seconds = out.stdout.split()
    return int(status), int(header) + int(body), float(seconds)


def run_air_checks():
    failed = 0
    login = ("--digest", "-u", f"me:{PASSWORD}")

    out = subprocess.run(["ping", "-c", "3", "-i", "8", "-W", "20", AIR_RADIO],
                         stdout=subprocess.PIPE, check=False).stdout.decode()
    good = (" received" in out) and (" 0 received" not in out)
    failed += not good
    print("OK  " if good else "FAIL", "ping", out.strip().split("\n")[-1],
          flush=True)
    for wanted, path, args in (
            (200, "/radio/", ()), (200, "/radio/status.json", ()),
            (200, "/radio/", login), (404, "/nothing", login),
            (200, "/radio/chat.txt?a=eva&n=0", ()),
            (200, "/radio/chat?a=eva", ()), (200, "/radio/board", ()),
            (200, "/now.rtx", login), (200, "/radio/channels", login),
            (403, "/radio/config", (*login, "-d", "t=1"))):
        time.sleep(20)  # The share of time recovers
        status, size, seconds = air_curl(path, *args)
        good = status == wanted
        failed += not good
        print("OK  " if good else "FAIL", f"{path}{' with login' * bool(args)}:"
              f" {status}, {size} bytes in {seconds:.0f} s", flush=True)

    time.sleep(60)
    start = time.monotonic()
    out = subprocess.run(
        [sys.executable, str(ROOT / "scripts/rtxctl.py"), "-p",
         f"udp:{AIR_RADIO}", "status"], stdout=subprocess.PIPE, check=False,
        env={**os.environ, "OPENRTX_PASSWORD": PASSWORD}).stdout
    good = b"squelch" in out
    failed += not good
    print("OK  " if good else "FAIL", "rtxctl status by radio in "
          f"{time.monotonic() - start:.0f} s")
    return failed


def main():
    global RADIO, PC, BASE
    options = [arg for arg in sys.argv[1:] if arg.startswith("--")]
    names = [arg for arg in sys.argv[1:] if not arg.startswith("--")]
    air = "--air" in options
    address = next((o for o in options if o in ADDRESSES), None)
    if address:
        RADIO, PC, prefix, setting = ADDRESSES[address]
        BASE = f"http://{RADIO}"
    else:
        prefix, setting = 8, None
    tool = Path(names[0] if names else
                ROOT / "build_linux/net_tap_tool").resolve()
    if IN_NAMESPACE not in os.environ:
        os.environ[IN_NAMESPACE] = "1"
        os.execvp("unshare", ["unshare", "-Urn", sys.executable, __file__,
                              *options, str(tool)])

    with tempfile.TemporaryDirectory() as directory:
        big = Path(directory) / "big"
        big.write_bytes(BIG)
        small = Path(directory) / "small"
        small.write_bytes(BIG[:SMALL])
        examples = ROOT / "scripts/examples/www"
        files = [f"{path}=/www/{path.name}" for path in examples.iterdir()]
        with subprocess.Popen(
                [tool, "-s", directory, "-w", PASSWORD, "-g",
                 *(["-a", "5"] * air),
                 *(["-n", setting] if setting else []),
                 f"{big}=/rec/big.wav", f"{small}=/rec/small.wav",
                 *files], cwd=directory,
                stdout=subprocess.PIPE) as radio:
            try:
                for line in radio.stdout:
                    if line == b"Ready\n":
                        break
                if air:
                    # Read on, or the tool stops at a full pipe
                    threading.Thread(target=radio.stdout.read,
                                     daemon=True).start()
                for command in (f"addr add {AIR_PC if air else PC}/{prefix} "
                                "dev radio0",
                                "link set radio0 mtu 500 up"):
                    subprocess.run(["ip", *command.split()], check=True)
                time.sleep(1)
                if air:
                    return 1 if run_air_checks() else 0
                failed = run_checks()
                with contextlib.suppress(subprocess.CalledProcessError,
                                         FileNotFoundError):
                    add_loss(10)
                    status, body = curl("/radio/recordings/small.wav")
                    good = (status == 200) and (body == BIG[:SMALL])
                    failed += 0 if good else 1
                    print("OK  " if good else "FAIL", "a file with 10 % of "
                          "the packets to the radio lost")
                if radio.poll() is not None:
                    print("FAIL the radio ended")
                    failed += 1
            finally:
                radio.kill()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
