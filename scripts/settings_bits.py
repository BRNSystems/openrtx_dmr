#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write the header with the place of each bit field of settings_t.

C has an offsetof() for the members of a structure but not for its bit
fields. The build runs this on core/settings.h, for the field table of
core/settings_table.c:

    python3 scripts/settings_bits.py openrtx/include/core/settings.h OUTPUT

A bit field called NAME gives SETTINGS_BIT_NAME, its first bit in the
structure, and SETTINGS_WIDTH_NAME. SETTINGS_BIT_FIELDS(X) is X(NAME) for
all of them, for the unit test. The bit fields of settings_t are uint8_t and
fill whole bytes, which this checks.
"""

import re
import sys
from pathlib import Path

HEADER = """/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Written by scripts/settings_bits.py from core/settings.h.
 */

#ifndef SETTINGS_BITS_H
#define SETTINGS_BITS_H

#include <stddef.h>
#include "core/settings.h"

// The first byte after a member
#define SETTINGS_AFTER(m) \\
    (offsetof(settings_t, m) + sizeof(((settings_t *)0)->m))
"""


class LayoutError(Exception):
    """settings_t does not look as this script expects."""


def structure(text):
    """The members and preprocessor lines of settings_t."""
    text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", text, flags=re.S)
    m = re.search(r"typedef struct\s*\{([^{}]*)\}"
                  r"\s*__attribute__\(\(packed\)\)\s*settings_t;", text)
    if m is None:
        raise LayoutError("no packed settings_t")
    for part in re.findall(r"^[ \t]*#[^\n]*|[^;#]+;", m.group(1), re.M):
        yield " ".join(part.split())


class Layout:
    """Writes the defines while it walks through the members."""

    def __init__(self):
        self.lines = []
        self.names = []
        # Where the next member is: a constant expression, and bytes past it
        self.base, self.past = "0", 0
        self.outside = []
        self.marks = 0

    def directive(self, line):
        """#ifdef and #endif: the next member has a place in either case."""
        if re.match(r"#\s*ifn?def \w+$", line):
            self.outside.append((self.base, self.past))
        elif re.match(r"#\s*endif", line):
            mark = f"SETTINGS_MARK_{self.marks}"
            self.marks += 1
            self.lines += [f"#define {mark} ({self.base} + {self.past})",
                           "#else"]
            base, past = self.outside.pop()
            self.lines.append(f"#define {mark} ({base} + {past})")
            self.base, self.past = mark, 0
        else:
            raise LayoutError(f"cannot follow {line!r}")
        self.lines.append(line)

    def bit_fields(self, fields):
        """The fields of one declaration."""
        bit = 0
        for field in fields:
            name, width = re.fullmatch(r"(\w+) ?: ?(\d+)", field).groups()
            width = int(width)
            if bit // 8 != (bit + width - 1) // 8:
                raise LayoutError(f"{name} crosses a byte")
            self.lines += [
                f"#define SETTINGS_BIT_{name} \\",
                f"    ((({self.base} + {self.past + bit // 8}) * 8)"
                f" + {bit % 8})",
                f"#define SETTINGS_WIDTH_{name} {width}",
            ]
            self.names.append(name)
            bit += width
        if bit % 8 != 0:
            raise LayoutError(f"{fields[-1]} does not end a byte")
        self.past += bit // 8

    def member(self, text):
        text = text.rstrip(";").strip()
        if ":" in text:
            m = re.fullmatch(r"uint8_t (.*)", text)
            if m is None:
                raise LayoutError(f"bit field that is no uint8_t: {text!r}")
            self.bit_fields([f.strip() for f in m.group(1).split(",")])
            return
        m = re.fullmatch(r"(?:struct )?\w+ (\w+)(?:\[[^\]]+\])?", text)
        if m is None:
            raise LayoutError(f"cannot follow {text!r}")
        self.base, self.past = f"SETTINGS_AFTER({m.group(1)})", 0


def bits_header(text):
    """The text of the header for the text of settings.h."""
    layout = Layout()
    conditional = []
    for part in structure(text):
        if part.startswith("#"):
            layout.directive(part)
            if re.match(r"#\s*endif", part):
                # The names of the block become one item of the list
                condition, first = conditional.pop()
                block = layout.names[first:]
                layout.names[first:] = [(condition, block)] if block else []
            else:
                conditional.append((part, len(layout.names)))
        else:
            layout.member(part)

    lists, blocks = [], []
    for i, name in enumerate(layout.names):
        if isinstance(name, str):
            lists.append(f"    X({name}) \\")
            continue
        condition, names = name
        call = f"SETTINGS_BIT_FIELDS_{i}"
        blocks += [condition, f"#define {call}(X) \\"]
        blocks += [f"    X({n}) \\" for n in names[:-1]]
        blocks += [f"    X({names[-1]})", "#else", f"#define {call}(X)",
                   "#endif"]
        lists.append(f"    {call}(X) \\")
    lists[-1] = lists[-1][:-2]

    end = ["// The place after the last member, to check it all",
           f"#define SETTINGS_BITS_SIZE ({layout.base} + {layout.past})"]
    return "\n".join([HEADER, *layout.lines, "", *end, "", *blocks,
                      "#define SETTINGS_BIT_FIELDS(X) \\", *lists, "",
                      "#endif // SETTINGS_BITS_H", ""])


def main():
    if len(sys.argv) != 3:
        print("usage: settings_bits.py settings.h OUTPUT", file=sys.stderr)
        return 2
    text = Path(sys.argv[1]).read_text(encoding="utf-8")
    Path(sys.argv[2]).write_text(bits_header(text), encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
