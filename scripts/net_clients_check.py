#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Try the radio's own use of the network with programs of the PC.

  scripts/net_clients_check.py [build_linux/net_tap_tool]

Runs net_tap_tool, the code of USB Network on a TAP device, in a user and
network namespace of its own: no root, no radio, and the network of the PC is
not touched. The radio's browser and terminal connect to a web server, a DNS
server (dnsmasq), a telnet server (busybox), nc and an IRC server of a few
lines; telnet and rtxctl.py's login are tried on its command line and chat.
Checks whose program is missing are skipped.
"""

import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "scripts"))
import rtxctl  # noqa: E402 pylint: disable=wrong-import-position

RADIO = "10.184.255.1"
PC = "10.184.55.92"
PASSWORD = "correct horse"
IN_NAMESPACE = "NET_CLIENTS_CHECK"
PAGE = b"""<!DOCTYPE html><title>Test</title><h1>Hello radio</h1>
<script>var x = "<p>no";</script><p>A &lt;page&gt; with <a href="/b.html">a
link</a>.""" + b"<p>More text." * 50


class Skipped(Exception):
    """A program is missing."""


class Radio:
    """The tool, and what its user does and sees."""

    def __init__(self, tool, directory):
        self.screen = ""
        self.lines = []
        self.process = subprocess.Popen(
            [tool, "-c", "-s", directory, "-w", PASSWORD], cwd=directory,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        for line in self.process.stdout:
            if line == b"Ready\n":
                break
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        for line in self.process.stdout:
            text = line.decode(errors="replace")
            if text == "--\n":
                self.lines = []
            else:
                self.lines.append(text)
                self.screen = "".join(self.lines)

    def do(self, command):
        self.process.stdin.write(command.encode() + b"\n")
        self.process.stdin.flush()

    def wait(self, text, seconds=15):
        end = time.monotonic() + seconds
        while text not in self.screen:
            if time.monotonic() > end:
                raise AssertionError(f"no {text!r} in {self.screen!r}")
            time.sleep(0.05)


def need(program):
    if shutil.which(program) is None:
        raise Skipped(program)


class Running:
    """A program while a check runs."""

    def __init__(self, *command, **options):
        need(command[0])
        self.process = subprocess.Popen(
            command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            stdin=subprocess.PIPE, **options)

    def __enter__(self):
        time.sleep(0.5)
        return self.process

    def __exit__(self, *_):
        self.process.kill()
        self.process.wait()


def check_web(radio):
    with tempfile.TemporaryDirectory() as directory:
        Path(directory, "a.html").write_bytes(PAGE)
        with Running(sys.executable, "-m", "http.server", "80",
                     cwd=directory):
            radio.do(f"web {PC}/a.html")
            radio.wait("[Page]")
            assert "Hello radio" in radio.screen, radio.screen
            assert "A <page> with" in radio.screen, radio.screen
            assert "var x" not in radio.screen, radio.screen
            radio.do(f"web {PC}/missing")
            radio.wait("File not found")
        radio.do(f"web {PC}/a.html")
        radio.wait("[Refused]")


def check_name(radio):
    with tempfile.TemporaryDirectory() as directory:
        Path(directory, "index.html").write_bytes(PAGE)
        with Running("dnsmasq", "-k", "-C", "/dev/null", "-u", "root", "-g",
                     "", "--no-resolv", "--no-hosts", "--pid-file=",
                     f"--address=/test.example/{PC}",
                     "--address=/nothing.example/"), \
                Running(sys.executable, "-m", "http.server", "80",
                        cwd=directory):
            radio.do("web www.test.example")
            radio.wait("[Page]")
            assert "Hello radio" in radio.screen, radio.screen
            radio.do("web nothing.example")
            radio.wait("[No such name]")


def check_telnet_out(radio):
    with Running("busybox", "telnetd", "-F", "-p", "23", "-l", "/bin/sh"):
        radio.do(f"telnet {PC}")
        radio.wait("[Connected]")
        radio.do("say echo $((6 * 7))")
        radio.wait("\n42\n")
        radio.do("say exit")
        radio.wait("[Closed]")


def check_nc_out(radio):
    for option, name in (("", "tcp"), ("-u", "udp")):
        with Running("ncat", "-l", *([option] if option else []), PC,
                     "4000") as nc:
            radio.do(f"{name} {PC}:4000")
            radio.wait("[Connected]")
            radio.do("say hello")
            assert nc.stdout.read(5) == b"hello"
            nc.stdin.write(b"from nc\n")
            nc.stdin.flush()
            radio.wait("from nc")


def check_irc(radio):
    with socket.create_server((PC, 6667)) as server:
        radio.do(f"irc {PC}")
        conn, _ = server.accept()
        with conn, conn.makefile("rw", newline="\r\n") as file:
            def expect(text):
                line = file.readline().rstrip()
                assert line == text, line

            def send(text):
                file.write(text + "\r\n")
                file.flush()

            expect("NICK radio")
            expect("USER radio 0 * :OpenRTX")
            send("PING :1234")
            expect("PONG :1234")
            send(":here 001 radio :Welcome")
            expect("JOIN #test")
            send(":bob!b@host PRIVMSG #test :hello")
            radio.wait("<bob> hello")
            radio.do("say hi bob")
            expect("PRIVMSG #test :hi bob")


def receive_until(sock, text):
    data = b""
    while text not in data:
        chunk = sock.recv(1000)
        assert chunk, data
        data += chunk
    return data


def check_shell(_radio):
    with socket.create_connection((RADIO, 23), timeout=10) as sock:
        greeting = receive_until(sock, b"answer: ")
        challenge = rtxctl.SHELL_GREETING.search(greeting)[1]
        sock.sendall(rtxctl.shell_answer(PASSWORD, challenge) + b"\r\n")
        receive_until(sock, b"> ")
        sock.sendall(b"freq 145.5\r\n")
        assert receive_until(sock, b"> ") == b"OK\r\n> "
        sock.sendall(b"status\r\n")
        assert b"145500000" in receive_until(sock, b"> ")
        sock.sendall(b"exit\r\n")
        assert sock.recv(100) == b""


def check_telnet_in(_radio):
    with Running("telnet", RADIO) as telnet:
        for line in (PASSWORD, "status", "exit"):
            telnet.stdin.write(line.encode() + b"\n")
            telnet.stdin.flush()
            time.sleep(0.5)
        out = telnet.stdout.read()
        assert b"Welcome" in out and b"Battery" in out, out


def check_radio_to_itself_is_refused(radio):
    radio.do(f"telnet {RADIO}")
    radio.wait("[")
    assert "Connected" not in radio.screen


def check_chat(radio):
    with socket.create_connection((RADIO, 87), timeout=10) as sock:
        receive_until(sock, b"Name: ")
        sock.sendall(b"anna\r\n")
        receive_until(sock, b"* Here: anna\r\n")
        radio.do("chat")
        receive_until(sock, b"* (radio) joined\r\n")
        radio.do("say hello")
        receive_until(sock, b"<(radio)> hello\r\n")
        sock.sendall(b"hi radio\r\n")
        radio.wait("<anna> hi radio")
    radio.wait("* anna left")


def main():
    tool = Path(sys.argv[1] if len(sys.argv) > 1 else
                ROOT / "build_linux/net_tap_tool").resolve()
    if IN_NAMESPACE not in os.environ:
        os.environ[IN_NAMESPACE] = "1"
        os.execvp("unshare", ["unshare", "-Urn", sys.executable, __file__,
                              str(tool)])

    failed = 0
    with tempfile.TemporaryDirectory() as directory:
        radio = Radio(tool, directory)
        try:
            for command in (f"addr add {PC}/8 dev radio0", "link set lo up",
                            "link set radio0 mtu 500 up"):
                subprocess.run(["ip", *command.split()], check=True)
            time.sleep(1)
            # The radio knows the PC's MAC address from its first packet, which
            # is a question for its address with DHCP
            subprocess.run(["ping", "-c", "1", "-W", "2", RADIO], check=True,
                           stdout=subprocess.DEVNULL)
            for name, check in list(globals().items()):
                if not name.startswith("check_"):
                    continue
                try:
                    check(radio)
                    print(f"OK   {name[6:]}", flush=True)
                except Skipped as program:
                    print(f"SKIP {name[6:]}: no {program}", flush=True)
                except Exception as error:  # pylint: disable=broad-except
                    failed += 1
                    print(f"FAIL {name[6:]}: {error!r:.400}", flush=True)
            if radio.process.poll() is not None:
                print("FAIL the radio ended")
                failed += 1
        finally:
            radio.process.kill()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
