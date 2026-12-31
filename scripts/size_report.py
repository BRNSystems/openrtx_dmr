#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Memory use of a firmware image, per region of its linker script.

Reads the ELF file itself (standard library only) and the MEMORY block of the
linker script. Prints the use of each region, the heap left between the end
of the static data and _heap_end, and the change against a stored baseline.
Fails when a region passes its threshold. Examples:

    size_report.py build_cm4/openrtx_mduv3x0p_mod \\
        --ld platform/mcu/STM32F4xx/linker_script_MDx.ld
    size_report.py build_cm4/openrtx_mduv3x0p_mod --ld ... --update
    size_report.py new.elf --ld ... --compare old.elf

The baseline (scripts/size_baseline.json) is keyed by the image's file name,
so one variant is never compared with another.
"""

from __future__ import annotations

import argparse
import ast
import json
import operator
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Container, Optional

BASELINE = Path(__file__).resolve().parent / "size_baseline.json"
THRESHOLDS = {"flash": 90.0, "smallram": 85.0, "largeram": 95.0}
DEFAULT_THRESHOLD = 90.0
TOP_SYMBOLS = 15

SHT_SYMTAB = 2
SHT_NOBITS = 8
SHF_ALLOC = 0x2
STT_OBJECT = 1
STT_FUNC = 2


@dataclass
class Section:
    name: str
    addr: int
    size: int
    loaded: bool  # Has bytes in the image: also takes flash


@dataclass
class Region:
    name: str
    origin: int
    length: int

    def holds(self, addr: int) -> bool:
        return self.origin <= addr < self.origin + self.length


# -- ELF ----------------------------------------------------------------------

def read_elf(data: bytes) -> tuple[list[Section], dict[str, int],
                                   dict[str, int]]:
    """Allocated sections, symbol values and sizes of a 32-bit little-endian
    ELF file."""
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("not a 32-bit little-endian ELF file")
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)

    headers = [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize)
               for i in range(shnum)]
    names_off = headers[shstrndx][4]

    def cstr(table: int, offset: int) -> str:
        end = data.index(b"\0", table + offset)
        return data[table + offset:end].decode()

    sections = []
    values: dict[str, int] = {}
    sizes: dict[str, int] = {}
    for name, stype, flags, addr, off, size, link, _i, _a, entsize in headers:
        if flags & SHF_ALLOC:
            sections.append(Section(cstr(names_off, name), addr, size,
                                    stype != SHT_NOBITS))
        if stype == SHT_SYMTAB:
            strtab = headers[link][4]
            for pos in range(off, off + size, entsize):
                sname, value, ssize, info, _o, _s = struct.unpack_from(
                    "<IIIBBH", data, pos)
                if sname == 0:
                    continue
                symbol = cstr(strtab, sname)
                values[symbol] = value
                if (info & 0xF) in (STT_OBJECT, STT_FUNC) and ssize:
                    sizes[symbol] = sizes.get(symbol, 0) + ssize
    return sections, values, sizes


# -- Linker script ------------------------------------------------------------

_OPS = {ast.Add: operator.add, ast.Sub: operator.sub,
        ast.Mult: operator.mul}


def _eval(node: ast.AST) -> int:
    if isinstance(node, ast.Constant) and isinstance(node.value, int):
        return node.value
    if isinstance(node, ast.BinOp) and type(node.op) in _OPS:
        return _OPS[type(node.op)](_eval(node.left), _eval(node.right))
    raise ValueError("unsupported expression in the linker script")


def ld_number(text: str, symbols: Container[str] = ()) -> int:
    """A linker script number expression: 1M - 48K - 0x200, or
    DEFINED(symbol) ? 1M : 512K with the symbols of the image."""
    choice = re.fullmatch(r"\s*DEFINED\s*\(\s*(\w+)\s*\)\s*\?([^:]+):(.+)",
                          text)
    if choice is not None:
        return ld_number(choice.group(2 if choice.group(1) in symbols else 3),
                         symbols)
    text = re.sub(r"\b(\d+)K\b", r"(\1*1024)", text)
    text = re.sub(r"\b(\d+)M\b", r"(\1*1048576)", text)
    return _eval(ast.parse(text.strip(), mode="eval").body)


def read_regions(script: str,
                 symbols: Container[str] = ()) -> list[Region]:
    script = re.sub(r"/\*.*?\*/", "", script, flags=re.S)
    block = re.search(r"MEMORY\s*{(.*?)}", script, flags=re.S)
    if block is None:
        raise ValueError("no MEMORY block in the linker script")
    regions = []
    for m in re.finditer(r"(\w+)\s*\([^)]*\)\s*:\s*ORIGIN\s*=\s*([^,]+),"
                         r"\s*LENGTH\s*=\s*([^\n]+)", block.group(1)):
        regions.append(Region(m.group(1), ld_number(m.group(2), symbols),
                              ld_number(m.group(3), symbols)))
    return regions


# -- Report -------------------------------------------------------------------

def region_use(sections: list[Section], regions: list[Region],
               load_region: str = "flash") -> dict[str, int]:
    """Bytes of each region: a section counts where it runs, and in the load
    region too when it has bytes in the image (initialised data)."""
    use = {r.name: 0 for r in regions}
    for sec in sections:
        region = next((r for r in regions if r.holds(sec.addr)), None)
        if region is None:
            continue
        use[region.name] += sec.size
        if sec.loaded and region.name != load_region and load_region in use:
            use[load_region] += sec.size
    return use


def heap_left(values: dict[str, int]) -> Optional[int]:
    if "_heap_end" in values and "_end" in values:
        return values["_heap_end"] - values["_end"]
    return None


def symbol_growth(new: dict[str, int], old: dict[str, int]):
    deltas = [(new.get(s, 0) - old.get(s, 0), s) for s in set(new) | set(old)]
    deltas = [d for d in deltas if d[0] != 0]
    deltas.sort(key=lambda d: (-abs(d[0]), d[1]))
    return deltas[:TOP_SYMBOLS]


def report(name: str, use: dict[str, int], regions: list[Region],
           heap: Optional[int], baseline: Optional[dict]) -> list[str]:
    """Print the table; return the regions over their threshold."""
    over = []
    print(f"{name}")
    print(f"  {'region':10s} {'used':>9s} {'size':>9s} {'use':>7s} "
          f"{'change':>8s}")
    for r in regions:
        pct = 100.0 * use[r.name] / r.length
        change = ""
        if baseline is not None and r.name in baseline.get("regions", {}):
            change = f"{use[r.name] - baseline['regions'][r.name]:+d}"
        limit = THRESHOLDS.get(r.name, DEFAULT_THRESHOLD)
        flag = "  OVER" if pct > limit else ""
        if flag:
            over.append(r.name)
        print(f"  {r.name:10s} {use[r.name]:9d} {r.length:9d} {pct:6.1f}% "
              f"{change:>8s}{flag}")
    if heap is not None:
        change = ""
        if baseline is not None and baseline.get("heap") is not None:
            change = f"{heap - baseline['heap']:+d}"
        print(f"  {'heap left':10s} {heap:9d} {'':9s} {'':7s} {change:>8s}  "
              "(before thread stacks)")
    return over


def main(argv: Optional[list[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("elf", help="firmware image, an ELF file")
    parser.add_argument("--ld", required=True, help="its linker script")
    parser.add_argument("--baseline", default=str(BASELINE),
                        help="baseline file (default: %(default)s)")
    parser.add_argument("--update", action="store_true",
                        help="store this image's use as its baseline")
    parser.add_argument("--compare", metavar="ELF",
                        help="list the symbols that changed against this image")
    args = parser.parse_args(argv)

    try:
        sections, values, sizes = read_elf(Path(args.elf).read_bytes())
        regions = read_regions(Path(args.ld).read_text(), values)
    except (OSError, ValueError) as err:
        print(f"Error: {err}", file=sys.stderr)
        return 2

    name = Path(args.elf).name
    use = region_use(sections, regions)
    heap = heap_left(values)

    path = Path(args.baseline)
    baselines = json.loads(path.read_text()) if path.exists() else {}
    over = report(name, use, regions, heap, baselines.get(name))

    if args.compare:
        _s, _v, old_sizes = read_elf(Path(args.compare).read_bytes())
        print(f"  symbols changed against {Path(args.compare).name}:")
        for delta, symbol in symbol_growth(sizes, old_sizes):
            print(f"    {delta:+7d}  {symbol}")

    if args.update:
        baselines[name] = {"regions": use, "heap": heap}
        path.write_text(json.dumps(baselines, indent=2, sort_keys=True)
                        + "\n")
        print(f"  baseline stored in {path}")

    if over:
        print(f"Error: over the threshold: {', '.join(over)}",
              file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
