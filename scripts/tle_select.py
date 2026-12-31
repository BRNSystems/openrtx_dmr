#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Make the satellite file of the radio (docs/specs/satellites.md) from a file
# of two-line elements already on this computer. Nothing is downloaded.
#   scripts/tle_select.py amateur.txt                 lists what is in it
#   scripts/tle_select.py amateur.txt -s ISS -s 7530 -o sats.txt
#   scripts/rtxctl.py put sats.txt /sat/sats.txt
import argparse
import sys

LINE_CHARS = 69
SATELLITES_MAX = 24     # SAT_LIST_MAX of core/sat_list.h
NAME_CHARS = 16         # TLE_NAME_SIZE of core/sgp4.h, without the NUL
DEEP_SPACE_MINUTES = 225
MINUTES_PER_DAY = 1440


def checksum_ok(line):
    total = sum(int(c) if c.isdigit() else c == "-" for c in line[:68])
    return line[68] == str(total % 10)


def is_element_line(line, number):
    return line.startswith(number + " ") and len(line) >= LINE_CHARS


def parse(text):
    """The satellites of a file: (name, line 1, line 2), and damaged ones."""
    found = []
    bad = 0
    title = ""
    first = None
    for line in text.splitlines():
        line = line.rstrip()
        if is_element_line(line, "1"):
            first = line
        elif is_element_line(line, "2"):
            ok = (first is not None and first[2:7] == line[2:7]
                  and checksum_ok(first) and checksum_ok(line))
            if ok:
                name = title[2:] if title.startswith("0 ") else title
                found.append((name or line[2:7].strip(), first, line))
            else:
                bad += 1
            title, first = "", None
        elif line and not line.startswith("#"):
            title, first = line, None
    return found, bad


def deep_space(sat):
    return MINUTES_PER_DAY / float(sat[2][52:63]) >= DEEP_SPACE_MINUTES


def wanted(sat, choices):
    number = sat[1][2:7].strip().lstrip("0")
    return any(c.lstrip("0") == number if c.isdigit()
               else c.lower() in sat[0].lower() for c in choices)


def main():
    parser = argparse.ArgumentParser(
        description="Pick satellites from a local file of two-line elements.")
    parser.add_argument("file", help="the elements, already downloaded")
    parser.add_argument("-s", "--satellite", action="append", default=[],
                        help="part of a name, or a catalogue number")
    parser.add_argument("-o", "--output", help="file to write; else a list")
    args = parser.parse_args()

    with open(args.file, encoding="ascii", errors="replace") as f:
        sats, bad = parse(f.read())
    if bad:
        print(f"{bad} damaged, left out", file=sys.stderr)
    if args.satellite:
        sats = [s for s in sats if wanted(s, args.satellite)]
    for sat in [s for s in sats if deep_space(s)]:
        print(f"{sat[0]}: too high for the radio, left out", file=sys.stderr)
    sats = [s for s in sats if not deep_space(s)]

    if not args.output:
        for name, first, _ in sats:
            print(f"{first[2:7]}  {name}")
        return 0
    if not sats:
        sys.exit("No satellite found")
    if len(sats) > SATELLITES_MAX:
        print(f"{len(sats)} satellites: the radio reads {SATELLITES_MAX}",
              file=sys.stderr)
    with open(args.output, "w", encoding="ascii") as f:
        for name, first, second in sats:
            f.write(f"{name[:NAME_CHARS]}\n{first[:LINE_CHARS]}\n"
                    f"{second[:LINE_CHARS]}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
