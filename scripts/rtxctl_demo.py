#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""The demo of rtxctl.py: files that show what the radio can do.

The files are those of scripts/demo/volume, in the directories they have on
the radio. /demo/manifest.txt on the radio has the SHA-256 of each file as it
was put there. By it an update and the removal know the files of the demo from
those of the user: a file with another checksum is left alone.

    <sha256> <path>          a file of the demo; an interrupted install may
                             leave two lines of one path
    dir <path>               a directory it made

demo-settings changes the settings of scripts/demo/settings.ini and keeps
each old value and its own one in /config/settings-demo.json. The web pages
and the host link by network never show a name that starts with
/config/settings: the file holds the network password if the demo set it.
"""

from __future__ import annotations

import getpass
import hashlib
import json
import os
import sys
from pathlib import Path

DEMO = Path(__file__).resolve().parent / "demo"
MANIFEST = "/demo/manifest.txt"
RECORD = "/config/settings-demo.json"
MANIFEST_HEAD = "# Files of rtxctl.py demo-install. demo-remove needs this.\n"
RESERVE_BLOCKS = 64  # Left free, for the radio's own files
DIR_BLOCKS = 2       # Of a directory in littlefs
PASSWORD_SIZES = range(6, 21)

# What settings.ini of the demo may change: nothing that transmits
ALLOWED = ("net_services", "net_change", "net_page_", "net_chat", "event_log")


def checksum(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def demo_files(root: Path = DEMO / "volume") -> dict[str, bytes]:
    """Path on the radio and content of each file."""
    return {"/" + path.relative_to(root).as_posix(): path.read_bytes()
            for path in sorted(root.rglob("*"))
            if path.is_file() and not path.name.startswith(".")
            and not path.name.endswith("~")}


def demo_settings(path: Path = DEMO / "settings.ini") -> dict[str, str]:
    settings = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        name, equals, value = (part.strip() for part in line.partition("="))
        if not equals or name.startswith(";"):
            continue
        if not name.startswith(ALLOWED):
            raise ValueError(f"{name}: not a setting for a demo")
        settings[name] = value
    return settings


class Demo:
    """The commands. tools is the module rtxctl, which may be __main__."""

    def __init__(self, tools, link) -> None:
        self.tools = tools
        self.link = link
        self.hashes: dict[str, set[str]] = {}  # By path, of the manifest
        self.dirs: list[str] = []

    # Files

    def read(self, path: str):
        """Content of a file, None without one."""
        try:
            return self.tools.fs_read(self.link, path)
        except self.tools.LinkError as err:
            if err.status != -self.tools.ENOENT:
                raise
            return None

    def load_manifest(self) -> None:
        text = (self.read(MANIFEST) or b"").decode(errors="replace")
        for line in text.splitlines():
            first, _, path = line.partition(" ")
            if not path.startswith("/"):
                continue
            if first == "dir":
                self.dirs.append(path)
            else:
                self.hashes.setdefault(path, set()).add(first)

    def make_dirs(self, path: str) -> None:
        """Make the directories of a file and note the new ones."""
        parts = path.split("/")[1:-1]
        for i in range(len(parts)):
            directory = "/" + "/".join(parts[:i + 1])
            try:
                self.tools.fs_mkdir(self.link, directory)
            except self.tools.LinkError as err:
                if err.status != -self.tools.EEXIST:
                    raise
            else:
                if directory not in self.dirs:
                    self.dirs.append(directory)

    def save_manifest(self) -> None:
        self.make_dirs(MANIFEST)
        lines = [f"dir {path}" for path in self.dirs]
        lines += [f"{value} {path}" for path in sorted(self.hashes)
                  for value in sorted(self.hashes[path])]
        self.tools.fs_put(self.link, MANIFEST,
                          (MANIFEST_HEAD + "\n".join(lines) + "\n").encode())

    def state(self, path: str, data=None) -> str:
        """Of a file on the radio: missing, same as data, ours or foreign."""
        found = self.read(path)
        if found is None:
            return "missing"
        if found == data:
            return "same"
        ours = checksum(found) in self.hashes.get(path, ())
        return "ours" if ours else "foreign"

    def check_space(self, files: dict[str, bytes]) -> None:
        block, count, used = self.tools.fs_usage(self.link)
        needed = sum(-(-len(data) // block) for data in files.values())
        needed += DIR_BLOCKS * len({path.rsplit("/", 1)[0] for path in files})
        free = count - used
        print(f"{free * block // 1024} KB free on the radio, "
              f"{needed * block // 1024} KB needed")
        if needed and free < needed + RESERVE_BLOCKS:
            raise self.tools.LinkError(
                f"not enough space: {RESERVE_BLOCKS * block // 1024} KB have "
                "to stay free")

    def install(self, force: bool = False, dry_run: bool = False) -> None:
        files = demo_files()
        self.load_manifest()
        states = {path: self.state(path, data)
                  for path, data in files.items()}
        write = {path: files[path] for path, state in states.items()
                 if state in ("missing", "ours")
                 or (force and state == "foreign")}
        kept = [path for path, state in states.items()
                if state == "foreign" and not force]
        # Of an older demo, and no longer in this one
        old = [path for path in self.hashes if path not in files]
        self.check_space(write)

        if dry_run:
            for path in write:
                print(f"would write {path}, {len(write[path])} bytes")
        else:
            for path, state in states.items():
                if state == "same":
                    self.hashes[path] = {checksum(files[path])}
            self.write_files(write)
            for path in old:
                self.remove_file(path)
            self.save_manifest()
        for path in kept:
            print(f"kept your {path}: --force writes over it")
        done = "to write" if dry_run else "written"
        same = sum(state == "same" for state in states.values())
        print(f"{len(write)} files {done}, "
              f"{sum(map(len, write.values()))} bytes; {same} were there, "
              f"{len(kept)} of yours kept")

    def write_files(self, files: dict[str, bytes]) -> None:
        # Noted before they are written: an install cut short leaves nothing
        # that nobody knows
        for path, data in files.items():
            self.hashes.setdefault(path, set()).add(checksum(data))
            self.make_dirs(path)
        self.save_manifest()
        for path, data in files.items():
            self.tools.fs_put(self.link, path, data)
            self.hashes[path] = {checksum(data)}
            print(f"  {path}")

    def remove_file(self, path: str) -> bool:
        """Remove a file of the manifest if it is as the demo left it."""
        state = self.state(path)
        if state == "foreign":
            print(f"kept {path}: it was changed")
        elif state == "ours":
            self.tools.fs_remove(self.link, path)
        self.hashes.pop(path)
        return state == "ours"

    def stop_scripts(self) -> None:
        """Those about to go: none runs on or is missed at power-on."""
        tools = self.tools
        for name, running, autostart in tools.script_list(self.link):
            if self.state(f"{tools.SCRIPT_DIR}/{name}{tools.SCRIPT_SUFFIX}") \
                    != "ours":
                continue
            if running:
                tools.script_command(self.link, tools.SCRIPT_STOP,
                                     name.encode())
            if autostart:
                tools.script_command(self.link, tools.SCRIPT_AUTOSTART,
                                     b"\0" + name.encode())

    def remove(self) -> None:
        self.settings_off()
        self.load_manifest()
        if not self.hashes:
            print("no demo files on the radio")
            return

        self.stop_scripts()
        count = sum([self.remove_file(path) for path in list(self.hashes)])
        self.tools.fs_remove(self.link, MANIFEST)
        for path in sorted(self.dirs, key=len, reverse=True):
            try:
                self.tools.fs_remove(self.link, path)
            except self.tools.LinkError:
                pass  # Something else is in it by now, or it is gone
        print(f"{count} files removed. What the scripts wrote is still in "
              f"{self.tools.SCRIPT_LOG_DIR}")

    # Settings

    def settings_now(self) -> dict[str, str]:
        self.tools.config_save(self.link)
        text = self.read(self.tools.CONFIG_SETTINGS_PATH) or b""
        values = {}
        for line in text.decode(errors="replace").splitlines():
            name, equals, value = line.partition("=")
            value = value.strip()
            if not equals or name.lstrip().startswith((";", "#")):
                continue
            if not value.startswith('"'):
                value = value.split(";")[0].strip()
            elif not value.endswith('"'):
                value = value[:value.rindex('"') + 1]
            values[name.strip()] = self.tools.unquote(value)
        # A volume just formatted. Without this a password would look unset
        if "net_password" not in values:
            raise self.tools.LinkError(
                "the radio has not written its settings.ini yet: change any "
                "setting on it, such as the brightness, and try again")
        return values

    def ask_password(self) -> str:
        """A new network password; not from the arguments, which other users
        of the PC can read."""
        password = os.environ.get("OPENRTX_PASSWORD")
        if password is None:
            if not sys.stdin.isatty():
                raise self.tools.LinkError(
                    "the pages of the demo need a network password and the "
                    "radio has none: set OPENRTX_PASSWORD, or run this in a "
                    "terminal")
            print("The pages need a network password and the radio has none. "
                  "Choose one, 6 to 20 characters.")
            password = getpass.getpass("New password: ")
            if getpass.getpass("Again: ") != password:
                raise self.tools.LinkError("they are not the same")
        if len(password.encode()) not in PASSWORD_SIZES:
            raise self.tools.LinkError("the password needs 6 to 20 characters")
        return password

    def load_record(self) -> dict[str, list[str]]:
        try:
            return json.loads(self.read(RECORD) or b"{}")
        except ValueError:
            raise self.tools.LinkError(
                f"{RECORD} on the radio cannot be read: put the settings "
                "back by hand and delete it") from None

    def settings_on(self) -> None:
        wanted = demo_settings()
        now = self.settings_now()
        if now.get("net_air", "0") != "0":
            raise self.tools.LinkError(
                "net_air is on: the radio would transmit the pages of the "
                "demo when somebody asks. Switch it off first, USB Network > "
                "By radio > Answer")
        for name in [name for name in wanted if name not in now]:
            print(f"this firmware has no {name}")
            del wanted[name]
        # First of all, so that nothing is open without it
        if not now.get("net_password"):
            wanted = {"net_password": self.ask_password(), **wanted}

        change = {name: value for name, value in wanted.items()
                  if now.get(name, "") != value}
        record = self.load_record()
        for name, value in change.items():
            old = record[name][0] if name in record else now.get(name, "")
            record[name] = [old, value]
        if not change:
            print("all of it is on")
            return

        self.tools.fs_put(self.link, RECORD, json.dumps(record).encode())
        for name, value in change.items():
            self.set(name, value)
        self.tools.config_save(self.link)
        print("switched on: " + ", ".join(change))
        print("Now open Menu > USB Network on the radio, and on the PC "
              "http://10.184.255.1/")

    def settings_off(self) -> None:
        record = self.load_record()
        if not record:
            return

        now = self.settings_now()
        # The password goes last, after what it protects
        for name, (old, ours) in reversed(record.items()):
            if now.get(name, "") == ours:
                self.set(name, old)
            else:
                print(f"kept {name}: it was changed")
        self.tools.config_save(self.link)
        self.tools.fs_remove(self.link, RECORD)
        print("settings are as before the demo")

    def set(self, name: str, value: str) -> None:
        if not self.tools.config_set_direct(self.link, name, value):
            raise self.tools.LinkError(f"{name}: the radio cannot set it")
