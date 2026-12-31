#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pack the help of the settings, 50 KB of text, into a header of 20 KB.

    python3 scripts/help_pack.py OUTPUT

The build runs it on the table help[] of openrtx/src/core/settings_help.c,
which the compiler then leaves out. The text of a setting is its three parts
with PART_END between them. It is packed by pairs: the pair of codes that
occurs most often becomes a new code, again and again, so common words end up
as one code. A code is a character below FIRST_PAIR, else the number of a
pair. All codes have the same number of bits: first the two codes of each
pair, then the texts, each ended by a 0. core/settings_help.c reads it.
"""

import sys
from collections import Counter, defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import settings_doc  # noqa: E402

FIRST_PAIR = 128
PART_END = "\x01"
MIN_COUNT = 3  # A pair of two codes takes the space of two uses
PLUS = "PLATFORM_MDUV3x0P"

HEADER = """/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Written by scripts/help_pack.py from core/settings_help.c.
 */

#ifndef SETTINGS_HELP_PACKED_H
#define SETTINGS_HELP_PACKED_H
"""


def read_texts(plus):
    """The text of each setting on the Plus radio, or on the others."""
    src = settings_doc.Source()
    if not plus:
        del src.macros[PLUS]
    src.preprocess(settings_doc.HWCONFIG)
    for path in sorted(settings_doc.INCLUDE.rglob("*.h")):
        src.collect(src.preprocess(path))
    text = src.preprocess(settings_doc.CORE / "settings_help.c")
    texts = {}
    entries = settings_doc.table_entries(
        src.expand(text), r"\bhelp\[SETTING_COUNT\]\s*=\s*")
    for sid, value in entries:
        _, args = settings_doc.call(value)
        parts = [(src.string(arg) or "").replace("\\n", "\n") for arg in args]
        texts[sid] = PART_END.join(parts)
    return texts


class Packer:
    """Replaces the most common pair of codes until none is worth it."""

    def __init__(self, texts):
        self.texts = [[ord(c) for c in text] for text in texts]
        for text in self.texts:
            if any(not 0 < c < FIRST_PAIR for c in text):
                raise ValueError("a text that is not ASCII")
        self.pairs = []
        self.saved = 0  # Codes that the last pair took out of the texts
        self.counts = Counter()
        self.places = defaultdict(set)
        for i in range(len(self.texts)):
            self.count(i, 1)

    def count(self, i, by):
        text = self.texts[i]
        for pair in zip(text, text[1:]):
            self.counts[pair] += by
            if by > 0:
                self.places[pair].add(i)

    def step(self):
        """One more pair, or False."""
        if not self.counts:
            return False
        pair, count = min(self.counts.items(), key=lambda x: (-x[1], x[0]))
        if count < MIN_COUNT:
            return False
        code = FIRST_PAIR + len(self.pairs)
        self.pairs.append(pair)
        self.saved = 0
        for i in sorted(self.places.pop(pair)):
            self.count(i, -1)
            old, new, k = self.texts[i], [], 0
            while k < len(old):
                if tuple(old[k:k + 2]) == pair:
                    new.append(code)
                    k += 2
                else:
                    new.append(old[k])
                    k += 1
            self.saved += len(old) - len(new)
            self.texts[i] = new
            self.count(i, 1)
        del self.counts[pair]
        return True

    def undo(self, pairs):
        """Back to the first pairs."""
        def plain(code):
            if code < FIRST_PAIR + pairs:
                return [code]
            first, second = self.pairs[code - FIRST_PAIR]
            return plain(first) + plain(second)

        self.texts = [[c for code in t for c in plain(code)]
                      for t in self.texts]
        del self.pairs[pairs:]

    def depth(self):
        """The most codes that wait while one is unpacked."""
        deep = [0] * FIRST_PAIR
        for first, second in self.pairs:
            deep.append(max(deep[first] + 1, deep[second]))
        return max(deep)


def pack(texts):
    """The packer at its smallest, and the bits of a code there."""
    packer = Packer(texts)
    left = sum(len(text) + 1 for text in packer.texts)
    sizes = []
    while packer.step():
        # A pair stores its two codes and saves one at each use
        left += 2 - packer.saved
        bits = (FIRST_PAIR + len(packer.pairs) - 1).bit_length()
        sizes.append((left * bits, len(packer.pairs), bits))
    _, pairs, bits = min(sizes)
    packer.undo(pairs)
    return packer, bits


def to_bytes(codes, bits):
    value, filled, out = 0, 0, bytearray()
    for code in codes:
        value |= code << filled
        filled += bits
        while filled >= 8:
            out.append(value & 0xFF)
            value >>= 8
            filled -= 8
    out.append(value)
    # The reader takes three bytes at a time
    return bytes(out) + b"\0\0"


def array(kind, name, values):
    lines = [f"static const {kind} {name}[{len(values)}] = {{"]
    line = "   "
    for value in values:
        if len(line) + len(f" {value},") > 80:
            lines.append(line)
            line = "   "
        line += f" {value},"
    return lines + [line, "};", ""]


def packed_header(texts, others):
    """texts of the Plus radio and of the others, by setting."""
    unique = list(dict.fromkeys([*texts.values(), *others.values()]))
    packer, bits = pack(unique)
    codes = [code for pair in packer.pairs for code in pair]
    starts = {}
    for text, packed in zip(unique, packer.texts):
        starts[text] = len(codes)
        codes += [*packed, 0]
    if len(codes) > 0xFFFF:
        raise ValueError("too long for 16 bits")

    lines = [
        HEADER,
        f"#define HELP_PART_END {ord(PART_END)}",
        f"#define HELP_FIRST_PAIR {FIRST_PAIR}",
        f"#define HELP_CODE_BITS {bits}",
        f"#define HELP_DEPTH {packer.depth()}",
        "",
        *array("uint8_t", "helpCodes", to_bytes(codes, bits)),
        "// The number of the first code of each setting",
        "static const uint16_t helpStarts[SETTING_COUNT] = {",
    ]
    for sid in texts:
        entry = f"    [SETTING_{sid}] = "
        if sid.startswith("NET_PAGE_"):
            entry = f"    [SETTING_NET_PAGE({sid})] = "
        plus, other = starts[texts[sid]], starts[others[sid]]
        if plus == other:
            lines.append(f"{entry}{plus},")
        else:
            lines += [f"#ifdef {PLUS}", f"{entry}{plus},", "#else",
                      f"{entry}{other},", "#endif"]
    lines += ["};", "", "#endif // SETTINGS_HELP_PACKED_H", ""]
    return "\n".join(lines)


def main():
    if len(sys.argv) != 2:
        print("usage: help_pack.py OUTPUT", file=sys.stderr)
        return 2
    Path(sys.argv[1]).write_text(
        packed_header(read_texts(True), read_texts(False)), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
