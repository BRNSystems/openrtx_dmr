#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tests of size_report.py. Run: python3 scripts/test_size_report.py"""

import json
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import size_report  # noqa: E402

LD = """
MEMORY
{
    /* Reserve space for bootloader and settings */
    flash(rx)    : ORIGIN = 0x0800C000, LENGTH = 1M - 48K - 128K
    smallram(wx) : ORIGIN = 0x10000000, LENGTH = 64K
    largeram(wx) : ORIGIN = 0x20000200, LENGTH = 128K-0x200
}
"""

SHT_PROGBITS = 1
SHT_STRTAB = 3
WA, AX = 0x3, 0x6


def make_elf(sections, symbols):
    """A minimal ELF32 file: sections (name, type, flags, addr, size) and
    symbols (name, value, size, type)."""
    shstr = b"\0" + b"".join(s[0].encode() + b"\0"
                             for s in sections) + b".symtab\0.strtab\0"
    strtab = b"\0" + b"".join(s[0].encode() + b"\0" for s in symbols)
    symtab = bytes(16)
    pos = 1
    for name, value, size, stype in symbols:
        symtab += struct.pack("<IIIBBH", pos, value, size, stype, 0, 1)
        pos += len(name) + 1

    blobs = [shstr, symtab, strtab]
    offsets = []
    body = b""
    base = 52
    for blob in blobs:
        offsets.append(base + len(body))
        body += blob
    shoff = base + len(body)

    def name_at(name):
        return shstr.index(name.encode() + b"\0")

    headers = [bytes(40)]
    for name, stype, flags, addr, size in sections:
        headers.append(struct.pack("<IIIIIIIIII", name_at(name), stype,
                                   flags, addr, 0, size, 0, 0, 4, 0))
    nsec = len(sections)
    # Order: null, the given sections, .symtab, .strtab, .shstrtab
    headers.append(struct.pack("<IIIIIIIIII", name_at(".symtab"), 2, 0, 0,
                               offsets[1], len(symtab), nsec + 2, 0, 4, 16))
    headers.append(struct.pack("<IIIIIIIIII", name_at(".strtab"),
                               SHT_STRTAB, 0, 0, offsets[2], len(strtab), 0,
                               0, 1, 0))
    headers.append(struct.pack("<IIIIIIIIII", 0, SHT_STRTAB, 0, 0,
                               offsets[0], len(shstr), 0, 0, 1, 0))
    shstrndx = nsec + 3

    ident = b"\x7fELF" + bytes([1, 1, 1]) + bytes(9)
    header = ident + struct.pack("<HHIIIIIHHHHHH", 2, 40, 1, 0, 0, shoff, 0,
                                 52, 0, 0, 40, len(headers), shstrndx)
    return header + body + b"".join(headers)


IMAGE = make_elf(
    [(".text", SHT_PROGBITS, AX, 0x0800C000, 1000),
     (".data", SHT_PROGBITS, WA, 0x10000000, 100),
     (".bss", size_report.SHT_NOBITS, WA, 0x10000064, 300),
     (".bss2", size_report.SHT_NOBITS, WA, 0x20000200, 2000),
     (".debug_info", SHT_PROGBITS, 0, 0, 5000)],
    [("main", 0x0800C001, 200, size_report.STT_FUNC),
     ("table", 0x0800C100, 64, size_report.STT_OBJECT),
     ("_end", 0x200009D0, 0, 0),
     ("_heap_end", 0x20020000, 0, 0)])


class LinkerScript(unittest.TestCase):
    def test_expressions(self):
        self.assertEqual(size_report.ld_number("1M - 48K - 128K"), 868352)
        self.assertEqual(size_report.ld_number("128K-0x200"), 130560)

    def test_choice_by_a_symbol(self):
        text = "DEFINED(_files) ? 1M - 48K : 1M - 48K - 128K"
        self.assertEqual(size_report.ld_number(text, {"_files": 1}), 999424)
        self.assertEqual(size_report.ld_number(text, {"main": 1}), 868352)
        regions = size_report.read_regions(
            LD.replace("1M - 48K - 128K", text), {"_files": 1})
        self.assertEqual(regions[0].length, 999424)

    def test_regions(self):
        regions = size_report.read_regions(LD)
        self.assertEqual([(r.name, r.origin, r.length) for r in regions],
                         [("flash", 0x0800C000, 868352),
                          ("smallram", 0x10000000, 65536),
                          ("largeram", 0x20000200, 130560)])


class Elf(unittest.TestCase):
    def test_sections_and_symbols(self):
        sections, values, sizes = size_report.read_elf(IMAGE)
        self.assertEqual([s.name for s in sections],
                         [".text", ".data", ".bss", ".bss2"])
        self.assertEqual(sizes, {"main": 200, "table": 64})
        self.assertEqual(size_report.heap_left(values), 0x20020000 - 0x200009D0)

    def test_initialised_data_counts_in_flash_too(self):
        sections, _v, _s = size_report.read_elf(IMAGE)
        use = size_report.region_use(sections,
                                     size_report.read_regions(LD))
        self.assertEqual(use, {"flash": 1100, "smallram": 400,
                               "largeram": 2000})

    def test_not_elf(self):
        with self.assertRaises(ValueError):
            size_report.read_elf(b"MZ" + bytes(60))

    def test_symbol_growth(self):
        growth = size_report.symbol_growth({"a": 10, "b": 5},
                                           {"a": 4, "c": 8})
        self.assertEqual(growth, [(-8, "c"), (6, "a"), (5, "b")])


class Baseline(unittest.TestCase):
    def test_update_then_compare(self):
        with tempfile.TemporaryDirectory() as tmp:
            elf = Path(tmp) / "openrtx_test"
            ld = Path(tmp) / "test.ld"
            base = Path(tmp) / "base.json"
            elf.write_bytes(IMAGE)
            ld.write_text(LD)
            args = [str(elf), "--ld", str(ld), "--baseline", str(base)]
            with redirect_stdout(StringIO()):
                self.assertEqual(size_report.main(args + ["--update"]), 0)
            stored = json.loads(base.read_text())["openrtx_test"]
            self.assertEqual(stored["regions"]["flash"], 1100)
            out = StringIO()
            with redirect_stdout(out):
                self.assertEqual(size_report.main(args), 0)
            self.assertIn("+0", out.getvalue())

    def test_threshold(self):
        with tempfile.TemporaryDirectory() as tmp:
            elf = Path(tmp) / "img"
            ld = Path(tmp) / "small.ld"
            elf.write_bytes(IMAGE)
            ld.write_text(LD.replace("1M - 48K - 128K", "1100"))
            with redirect_stdout(StringIO()), redirect_stderr(StringIO()):
                self.assertEqual(size_report.main(
                    [str(elf), "--ld", str(ld), "--baseline",
                     str(Path(tmp) / "none.json")]), 1)


if __name__ == "__main__":
    unittest.main()
