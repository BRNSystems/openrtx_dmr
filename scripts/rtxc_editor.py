#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Standalone OpenRTX .rtxc codeplug editor."""

from __future__ import annotations

import os
import struct
import tempfile
import time
import tkinter as tk
from dataclasses import dataclass
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

MAGIC = 0x43585452
VERSION = 0x0001
HEADER = struct.Struct("<QH32s32sQHHH")
CHANNEL_SIZE = 94
CONTACT_SIZE = 39
ZONE_HEADER = struct.Struct("<32sH")
CHANNEL_NAME = 16
CHANNEL_RX = 6
CHANNEL_TX = 10
CHANNEL_POWER = 2
CONTACT_NAME = 0
CONTACT_MODE = 32
CONTACT_DMR_ID = 33
CHANNEL_DMR_CONTACT = 91


class CodeplugError(ValueError):
    pass


def _fixed_text(data: bytes) -> str:
    return data.split(b"\0", 1)[0].decode("utf-8", errors="replace")


def _pack_text(text: str, size: int) -> bytes:
    raw = text.encode("utf-8")
    if len(raw) >= size:
        raise CodeplugError(f"text must be shorter than {size} encoded bytes")
    return raw + bytes(size - len(raw))


@dataclass
class Zone:
    name: str
    channels: list[int]


class Codeplug:
    def __init__(self) -> None:
        self.author = "OpenRTX"
        self.description = ""
        self.timestamp = int(time.time())
        self.channels: list[bytearray] = []
        self.contacts: list[bytearray] = []
        self.zones: list[Zone] = []

    @classmethod
    def parse(cls, data: bytes) -> Codeplug:
        if len(data) < HEADER.size:
            raise CodeplugError("file is shorter than the .rtxc header")
        magic, version, author, description, timestamp, contact_count, channel_count, zone_count = HEADER.unpack_from(data)
        if magic != MAGIC:
            raise CodeplugError("not an OpenRTX .rtxc codeplug")
        if version >> 8 != 0 or (version & 0xFF) > (VERSION & 0xFF):
            raise CodeplugError(f"unsupported .rtxc version {version:#06x}")

        contact_start = HEADER.size
        channel_start = contact_start + contact_count * CONTACT_SIZE
        offsets_start = channel_start + channel_count * CHANNEL_SIZE
        zone_data_start = offsets_start + zone_count * 4
        if zone_data_start > len(data):
            raise CodeplugError("counts extend beyond end of file")

        doc = cls()
        doc.author = _fixed_text(author)
        doc.description = _fixed_text(description)
        doc.timestamp = timestamp
        doc.contacts = [
            bytearray(data[contact_start + i * CONTACT_SIZE:contact_start + (i + 1) * CONTACT_SIZE])
            for i in range(contact_count)
        ]
        doc.channels = [
            bytearray(data[channel_start + i * CHANNEL_SIZE:channel_start + (i + 1) * CHANNEL_SIZE])
            for i in range(channel_count)
        ]

        offsets = [struct.unpack_from("<I", data, offsets_start + i * 4)[0]
                   for i in range(zone_count)]
        expected_offset = 0
        for index, offset in enumerate(offsets):
            record_start = zone_data_start + offset
            if offset != expected_offset or record_start + ZONE_HEADER.size > len(data):
                raise CodeplugError(f"invalid zone offset at entry {index}")
            name_bytes, member_count = ZONE_HEADER.unpack_from(data, record_start)
            record_end = record_start + ZONE_HEADER.size + member_count * 4
            if record_end > len(data):
                raise CodeplugError(f"zone {index + 1} members extend beyond end of file")
            members = list(struct.unpack_from(f"<{member_count}I", data, record_start + ZONE_HEADER.size)) if member_count else []
            if any(member >= channel_count for member in members):
                raise CodeplugError(f"zone {index + 1} contains an invalid channel index")
            doc.zones.append(Zone(_fixed_text(name_bytes), members))
            expected_offset = record_end - zone_data_start

        if zone_data_start + expected_offset != len(data):
            raise CodeplugError("zone data does not end at the end of the file")
        return doc

    @classmethod
    def load(cls, path: Path) -> Codeplug:
        return cls.parse(path.read_bytes())

    def encode(self) -> bytes:
        if max(len(self.channels), len(self.contacts), len(self.zones)) > 0xFFFF:
            raise CodeplugError("too many records for .rtxc version 0.1")
        for channel in self.channels:
            if len(channel) != CHANNEL_SIZE:
                raise CodeplugError("invalid channel record size")
        for contact in self.contacts:
            if len(contact) != CONTACT_SIZE:
                raise CodeplugError("invalid contact record size")
        contacts = b"".join(self.contacts)
        channels = b"".join(self.channels)
        offsets = bytearray()
        zone_records = bytearray()
        for zone in self.zones:
            if len(zone.channels) > 0xFFFF:
                raise CodeplugError("zone has too many channels")
            if any(index < 0 or index >= len(self.channels) for index in zone.channels):
                raise CodeplugError(f"zone {zone.name!r} contains an invalid channel")
            offsets += struct.pack("<I", len(zone_records))
            zone_records += ZONE_HEADER.pack(_pack_text(zone.name, 32), len(zone.channels))
            if zone.channels:
                zone_records += struct.pack(f"<{len(zone.channels)}I", *zone.channels)
        header = HEADER.pack(
            MAGIC, VERSION, _pack_text(self.author, 32),
            _pack_text(self.description, 32), self.timestamp,
            len(self.contacts), len(self.channels), len(self.zones),
        )
        return header + contacts + channels + offsets + zone_records

    def save_atomic(self, path: Path) -> None:
        payload = self.encode()
        path.parent.mkdir(parents=True, exist_ok=True)
        descriptor, temporary = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
        try:
            with os.fdopen(descriptor, "wb") as stream:
                stream.write(payload)
                stream.flush()
                os.fsync(stream.fileno())
            Codeplug.parse(Path(temporary).read_bytes())
            os.replace(temporary, path)
        except Exception:
            try:
                os.unlink(temporary)
            except FileNotFoundError:
                pass
            raise

    @staticmethod
    def new_channel(name: str = "New Channel") -> bytearray:
        record = bytearray(CHANNEL_SIZE)
        record[0] = 1  # FM
        record[CHANNEL_POWER:CHANNEL_POWER + 4] = struct.pack("<I", 1000)
        record[CHANNEL_NAME:CHANNEL_NAME + 32] = _pack_text(name, 32)
        return record

    @staticmethod
    def new_contact(name: str, dmr_id: int) -> bytearray:
        if not 0 <= dmr_id <= 0xFFFFFF:
            raise CodeplugError("DMR ID must be in the range 0..16777215")
        record = bytearray(CONTACT_SIZE)
        record[CONTACT_NAME:CONTACT_NAME + 32] = _pack_text(name, 32)
        record[CONTACT_MODE] = 2  # DMR
        struct.pack_into("<I", record, CONTACT_DMR_ID, dmr_id)
        return record


def channel_name(record: bytearray) -> str:
    return _fixed_text(record[CHANNEL_NAME:CHANNEL_NAME + 32])


def contact_name(record: bytearray) -> str:
    return _fixed_text(record[:32])


class Editor(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        self.title("OpenRTX Codeplug Editor")
        self.geometry("1040x690")
        self.minsize(820, 560)
        self.doc = Codeplug()
        self.path: Path | None = None
        self.dirty = False
        self.protocol("WM_DELETE_WINDOW", self.close)
        self._build()
        self._refresh_all()

    def _build(self) -> None:
        toolbar = ttk.Frame(self, padding=(12, 10))
        toolbar.pack(fill="x")
        ttk.Button(toolbar, text="Open", command=self.open_file).pack(side="left")
        ttk.Button(toolbar, text="Save", command=self.save).pack(side="left", padx=(6, 0))
        ttk.Button(toolbar, text="Save As", command=self.save_as).pack(side="left", padx=6)
        self.file_label = ttk.Label(toolbar, text="Untitled codeplug")
        self.file_label.pack(side="left", padx=12)
        self.status = ttk.Label(toolbar, text="")
        self.status.pack(side="right")

        self.tabs = ttk.Notebook(self)
        self.tabs.pack(fill="both", expand=True, padx=12, pady=(0, 12))
        self.channel_tab = ttk.Frame(self.tabs, padding=10)
        self.contact_tab = ttk.Frame(self.tabs, padding=10)
        self.zone_tab = ttk.Frame(self.tabs, padding=10)
        self.tabs.add(self.channel_tab, text="Channels")
        self.tabs.add(self.contact_tab, text="Contacts")
        self.tabs.add(self.zone_tab, text="Zones")
        self._build_channels()
        self._build_contacts()
        self._build_zones()

    def _build_channels(self) -> None:
        pane = ttk.Panedwindow(self.channel_tab, orient="horizontal")
        pane.pack(fill="both", expand=True)
        left = ttk.Frame(pane)
        right = ttk.Frame(pane, padding=(18, 0, 0, 0))
        pane.add(left, weight=1)
        pane.add(right, weight=2)
        self.channel_list = tk.Listbox(left, exportselection=False)
        self.channel_list.pack(fill="both", expand=True)
        self.channel_list.bind("<<ListboxSelect>>", self._select_channel)
        buttons = ttk.Frame(left)
        buttons.pack(fill="x", pady=(8, 0))
        ttk.Button(buttons, text="Add", command=self.add_channel).pack(side="left")
        ttk.Button(buttons, text="Remove", command=self.remove_channel).pack(side="left", padx=6)
        self.channel_fields = self._form(right, [
            ("Name", "channel_name"), ("Mode", "channel_mode"),
            ("RX frequency (Hz)", "channel_rx"), ("TX frequency (Hz)", "channel_tx"),
            ("Power (mW)", "channel_power"), ("Bandwidth (0/1)", "channel_bw"),
            ("DMR contact index (0-based)", "channel_contact"),
        ])
        ttk.Button(right, text="Apply channel changes", command=self.apply_channel).pack(anchor="w", pady=12)

    def _build_contacts(self) -> None:
        pane = ttk.Panedwindow(self.contact_tab, orient="horizontal")
        pane.pack(fill="both", expand=True)
        left = ttk.Frame(pane)
        right = ttk.Frame(pane, padding=(18, 0, 0, 0))
        pane.add(left, weight=1)
        pane.add(right, weight=1)
        self.contact_list = tk.Listbox(left, exportselection=False)
        self.contact_list.pack(fill="both", expand=True)
        self.contact_list.bind("<<ListboxSelect>>", self._select_contact)
        contact_buttons = ttk.Frame(left)
        contact_buttons.pack(fill="x", pady=(8, 0))
        ttk.Button(contact_buttons, text="Add DMR contact", command=self.add_contact).pack(side="left")
        ttk.Button(contact_buttons, text="Remove", command=self.remove_contact).pack(side="left", padx=6)
        self.contact_fields = self._form(right, [("Name", "contact_name"), ("DMR ID", "contact_id")])
        ttk.Button(right, text="Apply contact changes", command=self.apply_contact).pack(anchor="w", pady=12)

    def _build_zones(self) -> None:
        pane = ttk.Panedwindow(self.zone_tab, orient="horizontal")
        pane.pack(fill="both", expand=True)
        left = ttk.Frame(pane)
        right = ttk.Frame(pane, padding=(18, 0, 0, 0))
        pane.add(left, weight=1)
        pane.add(right, weight=2)
        self.zone_list = tk.Listbox(left, exportselection=False)
        self.zone_list.pack(fill="both", expand=True)
        self.zone_list.bind("<<ListboxSelect>>", self._select_zone)
        zone_buttons = ttk.Frame(left)
        zone_buttons.pack(fill="x", pady=(8, 0))
        ttk.Button(zone_buttons, text="Add zone", command=self.add_zone).pack(side="left")
        ttk.Button(zone_buttons, text="Remove", command=self.remove_zone).pack(side="left", padx=6)
        self.zone_name_var = tk.StringVar()
        ttk.Label(right, text="Zone name").pack(anchor="w")
        ttk.Entry(right, textvariable=self.zone_name_var).pack(fill="x", pady=(2, 10))
        ttk.Label(right, text="Channels in zone").pack(anchor="w")
        self.zone_channels = tk.Listbox(right, selectmode="extended", exportselection=False)
        self.zone_channels.pack(fill="both", expand=True, pady=4)
        ttk.Button(right, text="Apply zone changes", command=self.apply_zone).pack(anchor="w", pady=8)

    @staticmethod
    def _form(parent: ttk.Frame, rows: list[tuple[str, str]]) -> dict[str, tk.StringVar]:
        fields: dict[str, tk.StringVar] = {}
        for label, key in rows:
            ttk.Label(parent, text=label).pack(anchor="w", pady=(6, 0))
            variable = tk.StringVar()
            ttk.Entry(parent, textvariable=variable).pack(fill="x", pady=(2, 0))
            fields[key] = variable
        return fields

    def _changed(self) -> None:
        self.dirty = True
        self.status.configure(text="Unsaved changes")
        self._refresh_all()

    def _refresh_all(self) -> None:
        self.channel_list.delete(0, "end")
        for i, record in enumerate(self.doc.channels):
            self.channel_list.insert("end", f"{i + 1:04d}  {channel_name(record) or '(unnamed)'}")
        self.contact_list.delete(0, "end")
        for i, record in enumerate(self.doc.contacts):
            dmr_id = struct.unpack_from("<I", record, CONTACT_DMR_ID)[0] & 0xFFFFFF
            mode = record[CONTACT_MODE]
            kind = "DMR" if mode == 2 else f"mode {mode} (read-only)"
            self.contact_list.insert("end", f"{i + 1:04d}  {contact_name(record)}  {kind}  {dmr_id}")
        self.zone_list.delete(0, "end")
        for i, zone in enumerate(self.doc.zones):
            self.zone_list.insert("end", f"{i + 1:03d}  {zone.name} ({len(zone.channels)})")
        self.zone_channels.delete(0, "end")
        for i, record in enumerate(self.doc.channels):
            self.zone_channels.insert("end", f"{i + 1:04d}  {channel_name(record) or '(unnamed)'}")
        self.file_label.configure(text=str(self.path) if self.path else "Untitled codeplug")

    def _select_channel(self, _event: object = None) -> None:
        selection = self.channel_list.curselection()
        if not selection:
            return
        record = self.doc.channels[selection[0]]
        fields = self.channel_fields
        fields["channel_name"].set(channel_name(record))
        fields["channel_mode"].set(str(record[0]))
        fields["channel_power"].set(str(struct.unpack_from("<I", record, CHANNEL_POWER)[0]))
        fields["channel_rx"].set(str(struct.unpack_from("<I", record, CHANNEL_RX)[0]))
        fields["channel_tx"].set(str(struct.unpack_from("<I", record, CHANNEL_TX)[0]))
        fields["channel_bw"].set(str(record[1] & 0x03))
        fields["channel_contact"].set(str(struct.unpack_from("<H", record, CHANNEL_DMR_CONTACT)[0]))

    def add_channel(self) -> None:
        self.doc.channels.append(Codeplug.new_channel(f"Channel {len(self.doc.channels) + 1}"))
        self._changed()
        self.channel_list.selection_set(len(self.doc.channels) - 1)
        self._select_channel()

    def remove_channel(self) -> None:
        selection = self.channel_list.curselection()
        if not selection:
            return
        index = selection[0]
        del self.doc.channels[index]
        for zone in self.doc.zones:
            zone.channels = [item - (item > index) for item in zone.channels if item != index]
        self._changed()

    def apply_channel(self) -> None:
        selection = self.channel_list.curselection()
        if not selection:
            return
        index = selection[0]
        record = self.doc.channels[index]
        fields = self.channel_fields
        try:
            name = _pack_text(fields["channel_name"].get(), 32)
            mode = int(fields["channel_mode"].get())
            rx = int(fields["channel_rx"].get())
            tx = int(fields["channel_tx"].get())
            power = int(fields["channel_power"].get())
            bandwidth = int(fields["channel_bw"].get())
            contact_index = int(fields["channel_contact"].get())
            if (mode not in (1, 2, 3) or min(rx, tx, power, contact_index) < 0
                    or bandwidth not in (0, 1) or contact_index > 0xFFFF):
                raise CodeplugError("mode, frequencies, power, or bandwidth is out of range")
            if mode == 2 and contact_index >= len(self.doc.contacts):
                raise CodeplugError("DMR contact index does not exist")
            record[0] = mode
            record[1] = (record[1] & 0xFC) | bandwidth
            struct.pack_into("<I", record, CHANNEL_RX, rx)
            struct.pack_into("<I", record, CHANNEL_TX, tx)
            struct.pack_into("<I", record, CHANNEL_POWER, power)
            if mode == 2:
                struct.pack_into("<H", record, CHANNEL_DMR_CONTACT, contact_index)
            record[CHANNEL_NAME:CHANNEL_NAME + 32] = name
            self._changed()
        except (ValueError, CodeplugError, struct.error) as error:
            messagebox.showerror("Invalid channel", str(error), parent=self)

    def _select_contact(self, _event: object = None) -> None:
        selection = self.contact_list.curselection()
        if not selection:
            return
        record = self.doc.contacts[selection[0]]
        self.contact_fields["contact_name"].set(contact_name(record))
        self.contact_fields["contact_id"].set(str(struct.unpack_from("<I", record, CONTACT_DMR_ID)[0] & 0xFFFFFF))

    def remove_contact(self) -> None:
        selection = self.contact_list.curselection()
        if selection:
            removed = selection[0]
            if any(
                channel[0] == 2
                and struct.unpack_from("<H", channel, CHANNEL_DMR_CONTACT)[0] == removed
                for channel in self.doc.channels
            ):
                messagebox.showerror(
                    "Contact is in use",
                    "A DMR channel references this contact. Update those channels first.",
                    parent=self,
                )
                return
            del self.doc.contacts[removed]
            for channel in self.doc.channels:
                if channel[0] != 2:
                    continue
                contact_index = struct.unpack_from("<H", channel, CHANNEL_DMR_CONTACT)[0]
                if contact_index > removed:
                    struct.pack_into("<H", channel, CHANNEL_DMR_CONTACT, contact_index - 1)
            self._changed()

    def add_contact(self) -> None:
        try:
            contact = Codeplug.new_contact(f"Contact {len(self.doc.contacts) + 1}", 0)
        except CodeplugError as error:
            messagebox.showerror("Invalid contact", str(error), parent=self)
            return
        self.doc.contacts.append(contact)
        self._changed()
        self.contact_list.selection_set(len(self.doc.contacts) - 1)
        self._select_contact()

    def apply_contact(self) -> None:
        selection = self.contact_list.curselection()
        if not selection:
            return
        if self.doc.contacts[selection[0]][CONTACT_MODE] != 2:
            messagebox.showinfo("Read-only contact", "Only DMR contacts can be edited. This record remains preserved.", parent=self)
            return
        try:
            record = Codeplug.new_contact(
                self.contact_fields["contact_name"].get(),
                int(self.contact_fields["contact_id"].get()),
            )
            # Call type, receive tone and timeslot have no field here: kept
            flags = CONTACT_DMR_ID + 4
            record[flags] = self.doc.contacts[selection[0]][flags]
            self.doc.contacts[selection[0]] = record
            self._changed()
        except (ValueError, CodeplugError) as error:
            messagebox.showerror("Invalid contact", str(error), parent=self)

    def _select_zone(self, _event: object = None) -> None:
        selection = self.zone_list.curselection()
        if not selection:
            return
        zone = self.doc.zones[selection[0]]
        self.zone_name_var.set(zone.name)
        self.zone_channels.selection_clear(0, "end")
        for channel in zone.channels:
            self.zone_channels.selection_set(channel)

    def add_zone(self) -> None:
        self.doc.zones.append(Zone(f"Zone {len(self.doc.zones) + 1}", []))
        self._changed()
        self.zone_list.selection_set(len(self.doc.zones) - 1)
        self._select_zone()

    def remove_zone(self) -> None:
        selection = self.zone_list.curselection()
        if selection:
            del self.doc.zones[selection[0]]
            self._changed()

    def apply_zone(self) -> None:
        selection = self.zone_list.curselection()
        if not selection:
            return
        try:
            name = self.zone_name_var.get()
            _pack_text(name, 32)
            self.doc.zones[selection[0]] = Zone(name, list(self.zone_channels.curselection()))
            self._changed()
        except CodeplugError as error:
            messagebox.showerror("Invalid zone", str(error), parent=self)

    def open_file(self) -> None:
        if self.dirty and not messagebox.askyesno("Discard changes?", "Open another file and discard unsaved changes?", parent=self):
            return
        name = filedialog.askopenfilename(filetypes=[("OpenRTX codeplug", "*.rtxc"), ("All files", "*")])
        if not name:
            return
        try:
            self.doc = Codeplug.load(Path(name))
            self.path = Path(name)
            self.dirty = False
            self.status.configure(text="Loaded")
            self._refresh_all()
        except (OSError, CodeplugError) as error:
            messagebox.showerror("Cannot open codeplug", str(error), parent=self)

    def save(self) -> None:
        if self.path is None:
            self.save_as()
            return
        self._save_to(self.path)

    def save_as(self) -> None:
        name = filedialog.asksaveasfilename(defaultextension=".rtxc", filetypes=[("OpenRTX codeplug", "*.rtxc")])
        if name:
            self._save_to(Path(name))

    def _save_to(self, path: Path) -> None:
        try:
            self.doc.save_atomic(path)
            self.path = path
            self.dirty = False
            self.status.configure(text="Saved and validated")
            self._refresh_all()
        except (OSError, CodeplugError) as error:
            messagebox.showerror("Cannot save codeplug", str(error), parent=self)

    def close(self) -> None:
        if self.dirty and not messagebox.askyesno("Discard changes?", "Close without saving the current codeplug?", parent=self):
            return
        self.destroy()


def main() -> None:
    Editor().mainloop()


if __name__ == "__main__":
    main()
