#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of the demo of rtxctl.py, against a radio made of dictionaries."""

import contextlib
import io
import os
import re
import unittest
import unittest.mock

import rtxctl
import rtxctl_demo
from test_rtxctl import FakeFsRadio

HELLO = "/scripts/demo-hello.rtx"
INDEX = "/www/index.html"
SETTINGS = rtxctl.CONFIG_SETTINGS_PATH


class FakeRadio(FakeFsRadio):
    """With settings, saved as the radio does, and scripts."""

    def __init__(self) -> None:
        super().__init__()
        self.settings = {name: "0" for name in rtxctl_demo.demo_settings()}
        self.settings |= {"net_password": "", "net_air": "0",
                          "event_log": "1"}
        self.running = {}
        self.autostart = set()
        self.set_names = []
        self.saves = True
        self.fail_at = None  # The write of this path fails

    def command(self, cmd, payload=b"", timeout=0.5):
        if cmd == rtxctl.CMD_FS_INFO:
            return struct_info(self.files)
        if cmd == rtxctl.CMD_FS_WRITE and self.fail_at \
                and payload[5:].startswith(self.fail_at.encode()):
            raise rtxctl.LinkError("unplugged")
        if cmd == rtxctl.CMD_FS_MKDIR and payload.decode() in self.files:
            raise rtxctl.LinkError("fake", -rtxctl.EEXIST)
        if cmd != rtxctl.CMD_CONFIG:
            return super().command(cmd, payload, timeout)
        if payload[0] == rtxctl.CONFIG_SET:
            name, value = payload[1:].decode().split("\0")
            assert name in self.settings
            self.settings[name] = value
            self.set_names.append(name)
            return b""
        assert payload[0] == rtxctl.CONFIG_SAVE
        if not self.saves:
            return b"\x00"
        self.files.setdefault("/config", None)
        text = "".join(
            f'{name} = "{value}" ; text\n' if name == "net_password"
            else f"{name} = {value} ; 0..1\n"
            for name, value in self.settings.items())
        self.files[SETTINGS] = text.encode()
        return b"\x00"


def struct_info(files):
    return rtxctl.struct.pack("<III", 4096, 4096, 2 + len(files))


class DemoTest(unittest.TestCase):
    def setUp(self):
        self.radio = FakeRadio()
        self.scripts = []
        self.commands = []
        patches = (
            unittest.mock.patch.object(
                rtxctl, "script_list", lambda _link: self.scripts),
            unittest.mock.patch.object(
                rtxctl, "script_command",
                lambda _link, op, arg=b"": self.commands.append((op, arg))),
            unittest.mock.patch.dict(
                os.environ, {"OPENRTX_PASSWORD": "secret-1"}))
        for patch in patches:
            patch.start()
            self.addCleanup(patch.stop)

    def run_cli(self, *argv):
        args = rtxctl.build_parser().parse_args(argv)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            args.func(self.radio, args)
        return out.getvalue()

    # Files

    def test_install_and_remove(self):
        before = dict(self.radio.files)
        self.run_cli("demo-install")
        for path, data in rtxctl_demo.demo_files().items():
            self.assertEqual(bytes(self.radio.files[path]), data)
        self.assertFalse([p for p in self.radio.files if p.endswith("~")])
        self.run_cli("demo-remove")
        self.assertEqual(self.radio.files, before)

    def test_again_writes_nothing(self):
        self.run_cli("demo-install")
        self.radio.writes.clear()
        out = self.run_cli("demo-install")
        self.assertIn("0 files written", out)
        self.assertFalse([path for path, _ in self.radio.writes
                          if "manifest" not in path])

    def test_dry_run(self):
        out = self.run_cli("demo-install", "--dry-run")
        self.assertIn("would write " + HELLO, out)
        self.assertEqual(self.radio.files, {"/": None})

    def test_files_of_the_user_stay(self):
        self.radio.files |= {"/www": None, INDEX: b"mine"}
        out = self.run_cli("demo-install")
        self.assertIn("kept your " + INDEX, out)
        self.radio.files[HELLO] = b"changed"
        self.assertIn("kept your " + HELLO, self.run_cli("demo-install"))
        out = self.run_cli("demo-remove")
        self.assertIn("kept " + HELLO, out)
        self.assertEqual(self.radio.files[INDEX], b"mine")
        self.assertEqual(self.radio.files[HELLO], b"changed")
        self.assertNotIn("/demo", self.radio.files)
        self.assertNotIn("/www/demo", self.radio.files)

    def test_force(self):
        self.radio.files |= {"/www": None, INDEX: b"mine"}
        self.run_cli("demo-install", "--force")
        self.assertEqual(bytes(self.radio.files[INDEX]),
                         rtxctl_demo.demo_files()[INDEX])

    def test_newer_and_dropped_files(self):
        new = rtxctl_demo.demo_files()
        old = {**new, HELLO: b"old", "/demo/gone.txt": b"x",
               "/demo/mine.txt": b"y"}
        with unittest.mock.patch.object(rtxctl_demo, "demo_files",
                                        lambda: old):
            self.run_cli("demo-install")
        self.radio.files["/demo/mine.txt"] = b"changed"
        self.run_cli("demo-install")
        self.assertEqual(bytes(self.radio.files[HELLO]), new[HELLO])
        self.assertNotIn("/demo/gone.txt", self.radio.files)
        self.assertEqual(self.radio.files["/demo/mine.txt"], b"changed")

    def test_install_cut_short(self):
        self.radio.fail_at = INDEX
        with self.assertRaises(rtxctl.LinkError):
            self.run_cli("demo-install")
        self.assertIn(HELLO, self.radio.files)
        self.radio.fail_at = None
        self.run_cli("demo-remove")
        self.assertEqual(self.radio.files, {"/": None})

    def test_update_cut_short(self):
        new = rtxctl_demo.demo_files()
        with unittest.mock.patch.object(rtxctl_demo, "demo_files",
                                        lambda: {**new, INDEX: b"old"}):
            self.run_cli("demo-install")
        self.radio.fail_at = INDEX
        with self.assertRaises(rtxctl.LinkError):
            self.run_cli("demo-install")
        self.radio.fail_at = None
        # The old one is still known as ours
        self.assertNotIn("kept your", self.run_cli("demo-install"))
        self.assertEqual(bytes(self.radio.files[INDEX]), new[INDEX])

    def test_no_space(self):
        with unittest.mock.patch.object(rtxctl, "fs_usage",
                                        lambda _link: (4096, 4096, 4000)):
            with self.assertRaisesRegex(rtxctl.LinkError, "not enough"):
                self.run_cli("demo-install")
        self.assertEqual(self.radio.files, {"/": None})

    def test_scripts_are_stopped(self):
        self.run_cli("demo-install")
        self.scripts = [("demo-overs", True, True), ("mine", True, True)]
        self.run_cli("demo-remove")
        self.assertEqual(self.commands, [
            (rtxctl.SCRIPT_STOP, b"demo-overs"),
            (rtxctl.SCRIPT_AUTOSTART, b"\0demo-overs")])

    def test_remove_without_demo(self):
        self.assertIn("no demo files", self.run_cli("demo-remove"))
        self.assertEqual(self.radio.files, {"/": None})

    # Settings

    def test_settings_and_back(self):
        self.radio.settings["net_chat"] = "1"
        before = dict(self.radio.settings)
        out = self.run_cli("demo-settings", "on")
        self.assertNotIn("secret-1", out)
        self.assertEqual(self.radio.settings["net_services"], "1")
        self.assertEqual(self.radio.settings["net_password"], "secret-1")
        self.assertEqual(self.radio.set_names[0], "net_password")
        self.run_cli("demo-settings", "on")  # Keeps the first old values
        self.run_cli("demo-remove")
        self.assertEqual(self.radio.settings, before)
        self.assertEqual(self.radio.set_names[-1], "net_password")
        self.assertNotIn(rtxctl_demo.RECORD, self.radio.files)

    def test_password_of_the_user_stays(self):
        self.radio.settings["net_password"] = 'a;b "c'
        self.run_cli("demo-settings", "on")
        self.assertNotIn("net_password", self.radio.set_names)

    def test_settings_changed_since_stay(self):
        self.run_cli("demo-settings", "on")
        self.radio.settings["net_change"] = "0"
        self.radio.settings["net_password"] = "of-the-user"
        self.assertIn("kept net_password",
                      self.run_cli("demo-settings", "off"))
        self.assertEqual(self.radio.settings["net_password"], "of-the-user")
        self.assertEqual(self.radio.settings["net_services"], "0")

    def test_not_while_answering_by_radio(self):
        self.radio.settings["net_air"] = "1"
        with self.assertRaisesRegex(rtxctl.LinkError, "net_air"):
            self.run_cli("demo-settings", "on")
        self.assertEqual(self.radio.set_names, [])

    def test_nothing_without_a_settings_file(self):
        self.radio.settings["net_password"] = "of-the-user"
        self.radio.saves = False
        with self.assertRaisesRegex(rtxctl.LinkError, "settings.ini"):
            self.run_cli("demo-settings", "on")
        self.assertEqual(self.radio.set_names, [])

    def test_password_is_asked_for(self):
        del os.environ["OPENRTX_PASSWORD"]
        with unittest.mock.patch("sys.stdin", io.StringIO()):
            with self.assertRaisesRegex(rtxctl.LinkError, "OPENRTX_PASSWORD"):
                self.run_cli("demo-settings", "on")
        self.assertEqual(self.radio.set_names, [])
        os.environ["OPENRTX_PASSWORD"] = "short"
        with self.assertRaisesRegex(rtxctl.LinkError, "6 to 20"):
            self.run_cli("demo-settings", "on")

    # Contents of the demo

    def test_only_harmless_settings(self):
        names = rtxctl_demo.demo_settings()
        self.assertFalse([name for name in names if "air" in name])

    def test_one_script_may_transmit(self):
        sends = re.compile(r"^\s*(IF\s+)?(cw|sms|aprs|pocsag|rtty|hell|m17|"
                           r"ptt|call|play|sstv|beacon|ook|dtmf|ping)\b", re.M)
        found = [path for path, data in rtxctl_demo.demo_files().items()
                 if path.endswith(".rtx") and sends.search(data.decode())]
        self.assertEqual(found, ["/scripts/demo-send-tx.rtx"])

    def test_size_and_links(self):
        files = rtxctl_demo.demo_files()
        self.assertLess(sum(map(len, files.values())), 300_000)
        for path, data in files.items():
            if not path.endswith((".html", ".htm", ".rtx")) \
                    or not path.startswith("/www"):
                continue
            text = data.decode()
            self.assertNotRegex(text, r"(src|href)=\"?https?:", path)
            for link in re.findall(r"(?:href|src)=\"?([^\s\">]+)", text):
                if link.startswith(("/radio/", "data:")):
                    continue
                full = link if link.startswith("/") else "/demo/" + link
                self.assertIn("/www" + full, files, path)


if __name__ == "__main__":
    unittest.main()
