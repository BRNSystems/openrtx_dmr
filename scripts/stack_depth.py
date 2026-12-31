#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Deepest stack paths below a function, from the disassembly of an ELF file.

  scripts/devcontainer.sh python3 scripts/stack_depth.py ELF hostlinkThread

Counts the pushes and stack adjustments of each function and follows its
direct calls. Calls through pointers and recursion are not followed: calls
through pointers are listed with --indirect, so they can be added by hand
with --edge caller=callee. Functions of the same name in several files are
told apart by their address, as in finish@8012340. Interrupts and the context of a switched-out
thread come on top.
"""

import argparse
import collections
import re
import subprocess
import sys

LABEL = re.compile(r"^([0-9a-f]+) <(.+)>:$")
CALL = re.compile(r"\t(?:bl|b|b\.n|b\.w|blx)\t([0-9a-f]+) <")
SUB_SP = re.compile(r"\tsub(?:w|\.w)?\tsp, (?:sp, )?#(\d+)")
STORE_SP = re.compile(r"\tstr(?:\.w)?\t\w+, \[sp, #-(\d+)\]!")
INDIRECT = re.compile(r"\tblx\tr\d+|\tbx\tr[0-9]+")


def registers(text: str) -> int:
    """Number of registers in a list such as r4, r5-r7, lr."""
    count = 0
    for part in text.split(","):
        first, _, last = part.strip().partition("-")
        if last:
            count += int(last[1:]) - int(first[1:]) + 1
        else:
            count += 1
    return count


def function_names(lines) -> dict:
    """Name of the function at each address. Functions of one name, static in
    several files, get their address added: finish@8012340."""
    found = [LABEL.match(line) for line in lines]
    labels = [(int(m.group(1), 16), m.group(2)) for m in found if m]
    count = collections.Counter(name for _, name in labels)
    return {address: name if count[name] == 1 else f"{name}@{address:x}"
            for address, name in labels}


def parse(lines):
    """Frame bytes, calls and pointer calls of every function."""
    names = function_names(lines)
    frame, calls, indirect = {}, {}, set()
    name = None
    for line in lines:
        label = LABEL.match(line)
        if label:
            name = names[int(label.group(1), 16)]
            frame[name] = 0
            calls[name] = set()
            continue
        if name is None:
            continue
        push = re.search(r"\t(?:push|stmdb\tsp!,|push\.w)\s*\{([^}]*)\}", line)
        if push:
            frame[name] += 4 * registers(push.group(1))
        vpush = re.search(r"\tvpush\t\{([^}]*)\}", line)
        if vpush:
            size = 8 if vpush.group(1).startswith("d") else 4
            frame[name] += size * registers(vpush.group(1))
        for pattern in (SUB_SP, STORE_SP):
            found = pattern.search(line)
            if found:
                frame[name] += int(found.group(1))
        call = CALL.search(line)
        callee = names.get(int(call.group(1), 16)) if call else None
        if callee not in (None, name):
            calls[name].add(callee)
        elif INDIRECT.search(line):
            indirect.add(name)
    return frame, calls, indirect


def deepest(name, frame, calls, memo, active):
    """(bytes, path) of the deepest path from a function."""
    if name in memo:
        return memo[name]
    if name not in frame or name in active:
        return 0, []
    active.add(name)
    best = (0, [])
    for callee in sorted(calls[name]):
        found = deepest(callee, frame, calls, memo, active)
        if found[0] > best[0]:
            best = found
    active.discard(name)
    memo[name] = (frame[name] + best[0], [name] + best[1])
    return memo[name]


def reachable(name, calls):
    seen, todo = set(), [name]
    while todo:
        here = todo.pop()
        if here not in seen and here in calls:
            seen.add(here)
            todo += calls[here]
    return seen


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("elf")
    parser.add_argument("function")
    parser.add_argument("--objdump", default="arm-miosix-eabi-objdump")
    parser.add_argument("--edge", action="append", default=[],
                        metavar="CALLER=CALLEE", help="a call by pointer")
    parser.add_argument("--callees", action="store_true",
                        help="the depth below each direct callee")
    parser.add_argument("--indirect", action="store_true",
                        help="functions on the way that call by pointer")
    parser.add_argument("--large", type=int, metavar="BYTES",
                        help="functions on the way with a frame this large")
    args = parser.parse_args()

    listing = subprocess.run([args.objdump, "-d", "-C", "--no-show-raw-insn",
                              args.elf], capture_output=True, text=True,
                             check=True).stdout
    frame, calls, indirect = parse(listing.splitlines())
    if args.function not in frame:
        sys.exit(f"no function {args.function}")
    for edge in args.edge:
        caller, _, callee = edge.partition("=")
        if caller not in frame or callee not in frame:
            sys.exit(f"no such functions: {edge}")
        calls[caller].add(callee)

    memo = {}
    total, path = deepest(args.function, frame, calls, memo, set())
    print(f"{total} bytes")
    for name in path:
        print(f"  {frame[name]:5d}  {name}")
    if args.callees:
        print("below each callee:")
        for depth, name in sorted(((memo[c][0], c) for c in
                                   calls[args.function] if c in memo),
                                  reverse=True):
            print(f"  {depth:5d}  {name}")
    way = reachable(args.function, calls)
    if args.large:
        print(f"frames of {args.large} bytes or more:")
        for name in sorted(way, key=lambda n: -frame[n]):
            if frame[name] >= args.large:
                print(f"  {frame[name]:5d}  {name}")
    if args.indirect:
        print("calls by pointer in:", " ".join(sorted(way & indirect)))


if __name__ == "__main__":
    main()
