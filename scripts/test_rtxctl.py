#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of rtxctl.py that need no radio. Run: python3 scripts/test_rtxctl.py

The frame vectors are also in tests/unit/hostlink_frame.cpp, which checks the
radio's side of the framing against them.
"""

import argparse
import contextlib
import io
import json
import struct
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import rtxctl  # noqa: E402

PING_FRAME = "01012310"
PING_SLIP = "c001012310c0"
ESCAPE_FRAME = "1107c0db00100c"
ESCAPE_SLIP = "c01107dbdcdbdd00100cc0"


class Framing(unittest.TestCase):
    def test_crc_check_value(self):
        self.assertEqual(rtxctl.crc16(b"123456789"), 0x31C3)

    def test_frames_match_radio(self):
        self.assertEqual(rtxctl.build_frame(0x01, 0x01, b"").hex(),
                         PING_FRAME)
        self.assertEqual(rtxctl.build_frame(0x11, 0x07,
                                            bytes([0xC0, 0xDB, 0x00])).hex(),
                         ESCAPE_FRAME)

    def test_slip_matches_radio(self):
        self.assertEqual(rtxctl.slip_encode(bytes.fromhex(PING_FRAME)).hex(),
                         PING_SLIP)
        self.assertEqual(
            rtxctl.slip_encode(bytes.fromhex(ESCAPE_FRAME)).hex(),
            ESCAPE_SLIP)

    def test_decoder_skips_noise(self):
        dec = rtxctl.SlipDecoder()
        frames = dec.feed(b"debug text\xc0" + bytes.fromhex(ESCAPE_SLIP))
        self.assertEqual(frames[-1], bytes.fromhex(ESCAPE_FRAME))
        self.assertEqual(rtxctl.parse_frame(frames[-1]),
                         (0x11, 0x07, bytes([0xC0, 0xDB, 0x00])))

    def test_debug_text_between_frames(self):
        # As the radio sends them: printf text, each write ending with END
        stream = b"dmr: rx 3 bursts\r\n\xc0" + bytes.fromhex(PING_SLIP) \
            + b"stats ok\r\n\xc0" + bytes.fromhex(ESCAPE_SLIP)
        dec = rtxctl.SlipDecoder()
        frames, texts = rtxctl.split_stream(dec, stream[:7])
        self.assertEqual((frames, texts), ([], []))
        frames, texts = rtxctl.split_stream(dec, stream[7:])
        self.assertEqual(texts, [b"dmr: rx 3 bursts\r\n", b"stats ok\r\n"])
        self.assertEqual([f[0] for f in frames], [0x01, 0x11])

    def test_bad_crc_rejected(self):
        frame = bytearray(bytes.fromhex(PING_FRAME))
        frame[-1] ^= 1
        self.assertIsNone(rtxctl.parse_frame(bytes(frame)))


class Screen(unittest.TestCase):
    def test_rle_rows(self):
        white, red = 0xFFFF, 0xF800
        rows = bytes([100]) + struct.pack("<H", white) \
            + bytes([60]) + struct.pack("<H", red)
        rows += bytes([160]) + struct.pack("<H", red)
        payload = struct.pack("<BHHHB", rtxctl.SCREEN_RGB565_RLE, 160, 128,
                              10, 2) + rows
        decoded = list(rtxctl.decode_screen_rows(payload))
        self.assertEqual([y for y, _f, _p in decoded], [10, 11])
        self.assertEqual(decoded[0][2], [white] * 100 + [red] * 60)
        self.assertEqual(decoded[1][2], [red] * 160)
        self.assertEqual(rtxctl.rgb565_to_hex(red), "#ff0000")
        self.assertEqual(rtxctl.rgb565_to_hex(white), "#ffffff")

    def test_bw_rows(self):
        payload = struct.pack("<BHHHB", rtxctl.SCREEN_BW, 16, 8, 0, 1) \
            + bytes([0x01, 0x80])
        (_y, _fmt, pixels), = rtxctl.decode_screen_rows(payload)
        self.assertEqual(pixels, [1] + [0] * 14 + [1])


class IpOverDmr(unittest.TestCase):
    def test_radio_addresses(self):
        header = bytearray(20)
        header[0] = 0x45
        header[16:20] = bytes([12, 0x23, 0x37, 0xFC])
        self.assertEqual(rtxctl.ip_to_dmr_id(bytes(header)), 2308092)
        header[16] = 10
        self.assertIsNone(rtxctl.ip_to_dmr_id(bytes(header)))


class FakeNorRadio:
    """The NVM commands over a NOR flash: an erase sets a sector to 0xFF, a
    write can only clear bits. Area 0 is the flash, area 1 read only."""

    SECTOR = 4096

    def __init__(self, size: int = 4 * SECTOR) -> None:
        self.flash = bytearray(b"\xff" * size)
        self.calib = bytes(range(256))
        self.erases = 0
        self.writes = 0

    def command(self, cmd, payload=b"", timeout=0.5):
        if cmd == rtxctl.CMD_NVM_INFO:
            areas = [(len(self.flash), self.SECTOR,
                      rtxctl.NVM_WRITE | rtxctl.NVM_ERASE, b"External flash"),
                     (len(self.calib), 0, 0, b"Cal. data 1")]
            if payload[0] >= len(areas):
                raise rtxctl.LinkError("no area", -rtxctl.ENOENT)
            size, erase, flags, name = areas[payload[0]]
            return struct.pack("<IIB", size, erase, flags) + name
        area, offset = struct.unpack("<BI", payload[:5])
        mem = self.flash if area == 0 else self.calib
        if cmd == rtxctl.CMD_NVM_READ:
            (count,) = struct.unpack("<H", payload[5:7])
            assert count <= rtxctl.NVM_READ_MAX
            return bytes(mem[offset:offset + count])
        if cmd == rtxctl.CMD_NVM_ERASE:
            assert offset % self.SECTOR == 0
            self.flash[offset:offset + self.SECTOR] = b"\xff" * self.SECTOR
            self.erases += 1
            return b""
        if cmd == rtxctl.CMD_NVM_WRITE:
            data = payload[5:]
            assert len(data) <= rtxctl.NVM_WRITE_MAX
            for i, b in enumerate(data):
                self.flash[offset + i] &= b
            self.writes += 1
            return b""
        raise AssertionError(cmd)


def no_report(_name, _done, _total):
    pass


class Nvm(unittest.TestCase):
    def test_areas_listed_until_enoent(self):
        areas = rtxctl.nvm_areas(FakeNorRadio())
        self.assertEqual([a.name for a in areas],
                         ["External flash", "Cal. data 1"])
        self.assertEqual(areas[0].file_name, "00-external_flash.bin")
        self.assertEqual(areas[1].flags, 0)

    def test_read_in_chunks(self):
        radio = FakeNorRadio()
        self.assertEqual(rtxctl.nvm_read(radio, 1, 10, 200),
                         radio.calib[10:210])

    def test_restore_writes_only_changed_sectors(self):
        radio = FakeNorRadio()
        radio.flash[:] = bytes(i & 0x7F for i in range(len(radio.flash)))
        image = bytearray(radio.flash)
        image[5000] ^= 0xFF        # one byte of sector 1
        image[3 * 4096:] = b"\xff" * 4096  # sector 3 left erased
        area = rtxctl.nvm_areas(radio)[0]
        written, skipped = rtxctl.nvm_restore_area(radio, area, bytes(image),
                                                   no_report)
        self.assertEqual((written, skipped), (2, 2))
        self.assertEqual(radio.flash, image)
        self.assertEqual(radio.erases, 2)
        self.assertEqual(radio.writes, 16)  # sector 3 needs no page written

    def test_restore_refuses_read_only_and_wrong_size(self):
        radio = FakeNorRadio()
        flash, calib = rtxctl.nvm_areas(radio)
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.nvm_restore_area(radio, calib, bytes(256), no_report)
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.nvm_restore_area(radio, flash, bytes(100), no_report)

    def test_restore_detects_bad_read_back(self):
        radio = FakeNorRadio()
        radio.flash[0] = 0x00
        area = rtxctl.nvm_areas(radio)[0]
        original = radio.command

        def no_erase(cmd, payload=b"", timeout=0.5):
            if cmd == rtxctl.CMD_NVM_ERASE:
                return b""   # the erase does nothing: 0x00 stays
            return original(cmd, payload, timeout)

        radio.command = no_erase
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.nvm_restore_area(radio, area,
                                    b"\xaa" * len(radio.flash), no_report)


class FakeFsRadio:
    """The file system commands over a dictionary: path to bytes for files,
    path to None for directories. Responses are cut at FS_READ_MAX bytes,
    as on the radio."""

    def __init__(self) -> None:
        self.files = {"/": None}
        self.mounted = True
        self.formats = 0
        self.writes = []
        self.lose_response = set()  # write offsets answered once, then lost

    def _check(self, path: bytes) -> str:
        assert path.startswith(b"/") and len(path) <= rtxctl.FS_PATH_MAX
        return path.decode()

    def _parent(self, path: str) -> str:
        return path.rsplit("/", 1)[0] or "/"

    def _err(self, errno: int):
        return rtxctl.LinkError("fake", -errno)

    def command(self, cmd, payload=b"", timeout=0.5):
        if cmd == rtxctl.CMD_FS_FORMAT:
            if payload != rtxctl.FS_FORMAT_WORD:
                raise self._err(rtxctl.EINVAL)
            self.files = {"/": None}
            self.mounted = True
            self.formats += 1
            return b""
        if not self.mounted:
            raise self._err(rtxctl.ENODEV)
        if cmd == rtxctl.CMD_FS_INFO:
            return struct.pack("<III", 4096, 256, 2 + len(self.files))
        if cmd == rtxctl.CMD_FS_LIST:
            (first,) = struct.unpack("<H", payload[:2])
            path = self._check(payload[2:])
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            names = sorted(p for p in self.files
                           if p != "/" and self._parent(p) == path)
            out = b""
            for p in names[first:]:
                name = p.rsplit("/", 1)[1].encode()
                data = self.files[p]
                entry = struct.pack("<BIB", rtxctl.FS_TYPE_DIR if data is None
                                    else rtxctl.FS_TYPE_FILE,
                                    0 if data is None else len(data),
                                    len(name)) + name
                if len(out) + len(entry) > rtxctl.FS_READ_MAX:
                    break
                out += entry
            return out
        if cmd == rtxctl.CMD_FS_STAT:
            path = self._check(payload)
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            data = self.files[path]
            if data is None:
                return struct.pack("<BI", rtxctl.FS_TYPE_DIR, 0)
            return struct.pack("<BI", rtxctl.FS_TYPE_FILE, len(data))
        if cmd == rtxctl.CMD_FS_READ:
            offset, count = struct.unpack("<IH", payload[:6])
            assert 0 < count <= rtxctl.FS_READ_MAX
            path = self._check(payload[6:])
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            return bytes(self.files[path][offset:offset + count])
        if cmd == rtxctl.CMD_FS_WRITE:
            offset, path_len = struct.unpack("<IB", payload[:5])
            path = self._check(payload[5:5 + path_len])
            data = payload[5 + path_len:]
            assert len(data) <= rtxctl.FS_WRITE_MAX
            if self._parent(path) not in self.files:
                raise self._err(rtxctl.ENOENT)
            if offset == 0:
                self.files[path] = bytearray()
            elif path not in self.files:
                raise self._err(rtxctl.ENOENT)
            elif len(self.files[path]) != offset:
                raise self._err(rtxctl.EINVAL)
            self.files[path] += data
            self.writes.append((path, offset))
            if offset in self.lose_response:
                self.lose_response.discard(offset)
                raise rtxctl.LinkError("no response from the radio")
            return b""
        if cmd == rtxctl.CMD_FS_RENAME:
            old, new = (self._check(p) for p in payload.split(b"\0"))
            if old not in self.files:
                raise self._err(rtxctl.ENOENT)
            self.files[new] = self.files.pop(old)
            return b""
        if cmd == rtxctl.CMD_FS_REMOVE:
            path = self._check(payload)
            if path not in self.files:
                raise self._err(rtxctl.ENOENT)
            if any(self._parent(p) == path for p in self.files if p != "/"):
                raise self._err(39)
            del self.files[path]
            return b""
        if cmd == rtxctl.CMD_FS_MKDIR:
            path = self._check(payload)
            if path in self.files:
                raise self._err(17)
            self.files[path] = None
            return b""
        raise AssertionError(cmd)


class RetryingFsRadio(FakeFsRadio):
    """A lost response: the link sends the command again, as Link.command
    does after its timeout."""

    def command(self, cmd, payload=b"", timeout=0.5):
        try:
            return super().command(cmd, payload, timeout)
        except rtxctl.LinkError as err:
            if err.status != 0:
                raise
            return super().command(cmd, payload, timeout)


class Files(unittest.TestCase):
    def test_list_over_several_responses(self):
        radio = FakeFsRadio()
        for i in range(40):
            radio.files[f"/file_with_a_long_name_{i:04d}.txt"] = b"x" * i
        radio.files["/log"] = None
        entries = rtxctl.fs_list(radio, "/")
        self.assertEqual(len(entries), 41)
        log = next(e for e in entries if e.name == "log")
        self.assertTrue(log.is_dir)
        sizes = {e.name: e.size for e in entries if not e.is_dir}
        self.assertEqual(sizes["file_with_a_long_name_0039.txt"], 39)

    def test_get_in_chunks(self):
        radio = FakeFsRadio()
        data = bytes(i & 0xFF for i in range(3 * rtxctl.FS_READ_MAX))
        radio.files["/big.bin"] = bytearray(data)
        self.assertEqual(rtxctl.fs_read(radio, "/big.bin"), data)
        radio.files["/empty"] = bytearray()
        self.assertEqual(rtxctl.fs_read(radio, "/empty"), b"")

    def test_put_through_a_temporary_name(self):
        radio = FakeFsRadio()
        radio.files["/notes.txt"] = bytearray(b"old")
        data = bytes(range(256)) * 3 + b"end"
        rtxctl.fs_put(radio, "/notes.txt", data)
        self.assertEqual(bytes(radio.files["/notes.txt"]), data)
        self.assertNotIn("/notes.txt~", radio.files)
        self.assertEqual([w[0] for w in radio.writes],
                         ["/notes.txt~"] * 4)
        self.assertEqual([w[1] for w in radio.writes], [0, 256, 512, 768])

    def test_put_empty_file(self):
        radio = FakeFsRadio()
        rtxctl.fs_put(radio, "/empty", b"")
        self.assertEqual(radio.files["/empty"], bytearray())

    def test_put_survives_a_lost_response(self):
        radio = RetryingFsRadio()
        radio.lose_response = {256}
        data = bytes(700)
        rtxctl.fs_put(radio, "/a.bin", data)
        self.assertEqual(bytes(radio.files["/a.bin"]), data)

    def test_cut_transfer_keeps_the_old_file(self):
        radio = FakeFsRadio()
        radio.files["/notes.txt"] = bytearray(b"good")
        radio.lose_response = {256}
        with self.assertRaises(rtxctl.LinkError):
            rtxctl.fs_put(radio, "/notes.txt", bytes(700))
        self.assertEqual(bytes(radio.files["/notes.txt"]), b"good")

    def test_paths_checked(self):
        radio = FakeFsRadio()
        for bad in ("relative", "/" + "a" * rtxctl.FS_PATH_MAX, "/a\0b"):
            with self.assertRaises(rtxctl.LinkError):
                rtxctl.fs_stat(radio, bad)

    def test_format_needs_yes(self):
        radio = FakeFsRadio()
        radio.files["/a"] = bytearray(b"x")
        args = rtxctl.build_parser().parse_args(["fs-format"])
        with self.assertRaises(rtxctl.LinkError):
            args.func(radio, args)
        self.assertEqual(radio.formats, 0)
        args = rtxctl.build_parser().parse_args(["fs-format", "--yes"])
        args.func(radio, args)
        self.assertEqual(radio.formats, 1)
        self.assertEqual(radio.files, {"/": None})

    def test_log_without_previous(self):
        radio = FakeFsRadio()
        radio.files["/log"] = None
        radio.files["/log/current.txt"] = bytearray(b"    1.000 I fs: ok\n")
        args = rtxctl.build_parser().parse_args(["log", "--previous"])
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            args.func(radio, args)
        self.assertEqual(out.getvalue(), "    1.000 I fs: ok\n")

    def test_no_volume(self):
        radio = FakeFsRadio()
        radio.mounted = False
        with self.assertRaises(rtxctl.LinkError) as ctx:
            rtxctl.fs_list(radio, "/")
        self.assertEqual(ctx.exception.status, -rtxctl.ENODEV)
        self.assertIn("fs-format", rtxctl.status_text(-rtxctl.ENODEV))


class FakeRadio:
    """A radio with NVM areas, a file system and a codeplug: the NVM and file
    commands go to FakeNorRadio and FakeFsRadio, CPS_READ to the records
    below. Slot 1 of the contacts and channels is unused, as on a TYT
    codeplug; zone 0 lists channels 2 and 0."""

    def __init__(self, name: bytes = b"MD-UV3x0") -> None:
        self.name = name
        self.nvm = FakeNorRadio(64 * FakeNorRadio.SECTOR)
        self.nvm.flash[:] = bytes(i * 7 & 0xFF for i in range(len(self.nvm.flash)))
        self.fs = FakeFsRadio()
        self.fs.mounted = False
        self.commands = []
        contact = bytearray(39)
        contact[:4] = b"TG 9"
        self.contacts = [bytes(contact), None, bytes(contact)]
        self.channels = []
        for i in range(3):
            ch = bytearray(94)
            if i != 1:
                ch[16:19] = f"Ch{i}".encode()
            self.channels.append(bytes(ch) if i != 1 else None)
        zone = bytearray(34 + 4 * rtxctl.CPS_ZONE_MAX)
        zone[:6] = b"Zone A"
        struct.pack_into("<H", zone, 32, 3)
        struct.pack_into(f"<{rtxctl.CPS_ZONE_MAX}i", zone, 34,
                         2, 0, 7, *([-1] * (rtxctl.CPS_ZONE_MAX - 3)))
        self.zones = [bytes(zone)]
        group = bytearray(1 + 4 * rtxctl.CPS_RXGROUP_MAX)
        group[0] = 2
        struct.pack_into("<II", group, 1, 91, 2308)
        self.groups = [bytes(group)]

    def _records(self, kind):
        return {1: self.contacts, 2: self.channels, 3: self.zones,
                4: self.groups}[kind]

    def command(self, cmd, payload=b"", timeout=0.5):
        self.commands.append(cmd)
        if cmd == rtxctl.CMD_PING:
            return struct.pack("<BH10s", 1, 0, self.name)
        if rtxctl.CMD_NVM_INFO <= cmd <= rtxctl.CMD_NVM_WRITE:
            return self.nvm.command(cmd, payload, timeout)
        if cmd == rtxctl.CMD_FS_UNMOUNT:
            if not self.fs.mounted:
                raise rtxctl.LinkError("fake", -rtxctl.ENODEV)
            self.fs.mounted = False
            return b""
        if cmd == rtxctl.CMD_CPS_READ:
            kind, first = struct.unpack("<BH", payload)
            size = {k[0]: k[1] for k in rtxctl.CPS_KINDS.values()}[kind]
            records = self._records(kind)
            base = 1 if kind == 4 else 0
            count = (rtxctl.CPS_READ_MAX - 1) // (1 + size)
            out = bytearray([count])
            for pos in range(first, first + count):
                i = pos - base
                rec = records[i] if 0 <= i < len(records) else None
                out += bytes([rec is not None]) + (rec or bytes(size))
            return bytes(out)
        return self.fs.command(cmd, payload, timeout)


def backup(radio, directory, verify=True):
    args = argparse.Namespace(dir=str(directory), verify=verify)
    with contextlib.redirect_stdout(io.StringIO()), \
            contextlib.redirect_stderr(io.StringIO()):
        rtxctl.cmd_backup(radio, args)


def run(radio, *argv):
    args = rtxctl.build_parser().parse_args(list(argv))
    with contextlib.redirect_stdout(io.StringIO()), \
            contextlib.redirect_stderr(io.StringIO()):
        args.func(radio, args)


class Migration(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        self.radio = FakeRadio()

    def tearDown(self):
        self.tmp.cleanup()

    def test_backup_check_accepts_a_fresh_verified_backup(self):
        backup(self.radio, self.dir)
        manifest = json.loads((self.dir / rtxctl.MANIFEST).read_text())
        self.assertTrue(manifest["verified"])
        rtxctl.check_backup(self.radio, self.dir)

    def test_backup_check_refusals(self):
        backup(self.radio, self.dir, verify=False)
        with self.assertRaisesRegex(rtxctl.LinkError, "--verify"):
            rtxctl.check_backup(self.radio, self.dir)

        backup(self.radio, self.dir)
        with self.assertRaisesRegex(rtxctl.LinkError, "minutes old"):
            rtxctl.check_backup(self.radio, self.dir,
                                now=time.time() + 2 * 3600)
        with self.assertRaisesRegex(rtxctl.LinkError, "is a OTHER"):
            rtxctl.check_backup(FakeRadio(b"OTHER"), self.dir)

        self.radio.nvm.flash[0] ^= 0xFF          # the flash changed since
        with self.assertRaisesRegex(rtxctl.LinkError, "differs"):
            rtxctl.check_backup(self.radio, self.dir)
        self.radio.nvm.flash[0] ^= 0xFF

        self.radio.nvm.flash[FakeNorRadio.SECTOR] ^= 0xFF  # between the samples
        rtxctl.check_backup(self.radio, self.dir)
        with self.assertRaisesRegex(rtxctl.LinkError, "at 0x001000"), \
                contextlib.redirect_stderr(io.StringIO()):
            rtxctl.check_backup(self.radio, self.dir, full=True)
        with self.assertRaisesRegex(rtxctl.LinkError, "differs"), \
                contextlib.redirect_stderr(io.StringIO()):
            run(self.radio, "migrate", "--backup", str(self.dir),
                "--full-compare")
        self.radio.nvm.flash[FakeNorRadio.SECTOR] ^= 0xFF

        self.radio.nvm.calib = bytes(256)        # another unit
        with self.assertRaisesRegex(rtxctl.LinkError, "Cal. data 1"):
            rtxctl.check_backup(self.radio, self.dir)

        with self.assertRaisesRegex(rtxctl.LinkError, "no readable"):
            rtxctl.check_backup(self.radio, self.dir / "missing")

    def test_backup_file_checksum(self):
        backup(self.radio, self.dir)
        image = self.dir / "00-external_flash.bin"
        image.write_bytes(b"x" + image.read_bytes()[1:])
        with self.assertRaisesRegex(rtxctl.LinkError, "checksum"):
            rtxctl.check_backup(self.radio, self.dir)

    def test_export_keeps_indices(self):
        rtxc = rtxctl.rtxc_module()
        with contextlib.redirect_stderr(io.StringIO()):
            codeplug, groups, counts = rtxctl.export_codeplug(self.radio)
        self.assertEqual(counts, {"contact": 2, "channel": 2, "zone": 1,
                                  "rxgroup": 1})
        doc = rtxc.Codeplug.parse(codeplug)
        self.assertEqual(len(doc.contacts), 3)
        self.assertEqual(bytes(doc.contacts[1]), bytes(39))   # unused slot
        self.assertEqual(rtxc.channel_name(doc.channels[2]), "Ch2")
        self.assertEqual(doc.zones[0].name, "Zone A")
        self.assertEqual(doc.zones[0].channels, [2, 0])     # 7 is past the end
        self.assertEqual(len(groups), 4 * rtxctl.CPS_RXGROUP_MAX)
        self.assertEqual(struct.unpack_from("<III", groups), (91, 2308, 0))

    def test_migrate_needs_the_backup_and_yes(self):
        with self.assertRaises(rtxctl.LinkError):
            run(self.radio, "migrate", "--backup", str(self.dir))
        backup(self.radio, self.dir)
        with self.assertRaisesRegex(rtxctl.LinkError, "--yes"):
            run(self.radio, "migrate", "--backup", str(self.dir))
        self.assertEqual(self.radio.fs.formats, 0)
        self.assertTrue((self.dir / "codeplug.rtxc").exists())

        run(self.radio, "migrate", "--backup", str(self.dir), "--yes")
        files = self.radio.fs.files
        self.assertEqual(self.radio.fs.formats, 1)
        self.assertEqual(bytes(files[rtxctl.CPS_CODEPLUG]),
                         (self.dir / "codeplug.rtxc").read_bytes())
        self.assertEqual(bytes(files[rtxctl.CPS_RXGROUPS]),
                         (self.dir / "rxgroups.bin").read_bytes())
        with self.assertRaisesRegex(rtxctl.LinkError, "already migrated"):
            run(self.radio, "migrate", "--backup", str(self.dir), "--yes")

    def test_format_without_a_volume_needs_a_backup(self):
        with self.assertRaisesRegex(rtxctl.LinkError, "backup"):
            run(self.radio, "fs-format", "--yes")
        backup(self.radio, self.dir)
        run(self.radio, "fs-format", "--yes", "--backup", str(self.dir))
        self.assertEqual(self.radio.fs.formats, 1)

        emulator = FakeRadio(b"Linux")
        run(emulator, "fs-format", "--yes")
        self.assertEqual(emulator.fs.formats, 1)

    def test_restore_unmounts_first(self):
        backup(self.radio, self.dir)
        self.radio.fs.mounted = True
        run(self.radio, "restore", str(self.dir), "External flash", "--yes")
        self.assertIn(rtxctl.CMD_FS_UNMOUNT, self.radio.commands)
        self.assertFalse(self.radio.fs.mounted)


if __name__ == "__main__":
    unittest.main()
