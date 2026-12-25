#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Command files for rtxctl.py: rtxctl commands with DELAY, LOOP and IF.

A file holds one statement a line; blank lines and lines starting with #
are skipped. A statement is an rtxctl command line (`mode fm`), or one of

    DELAY <seconds>          sleep
    LOOP <n> ... END         repeat the block n times
    IF <command> ... [ELSE ...] END
                             run the command, then the first block when it
                             succeeded, the ELSE block when it failed
    ECHO <text>              print the text
    STOP                     end the script

Keywords are upper case, so they never clash with a command name. The file
is parsed into a tree first, so a syntax error stops it before anything runs.
"""

from __future__ import annotations

import shlex
import time
from dataclasses import dataclass, field
from typing import Callable, Optional, Union


class ScriptError(Exception):
    """A syntax error, or a failed command, at a line of the file."""

    def __init__(self, path: str, line: int, message: str):
        super().__init__(f"{path}:{line}: {message}")
        self.line = line


class CommandFailed(Exception):
    """Raised by the run callback when a command did not succeed."""


@dataclass
class Command:
    line: int
    argv: list[str]


@dataclass
class Delay:
    line: int
    seconds: float


@dataclass
class Echo:
    line: int
    text: str


@dataclass
class Stop:
    line: int


@dataclass
class Loop:
    line: int
    count: int
    body: list = field(default_factory=list)


@dataclass
class If:
    line: int
    argv: list[str]
    then: list = field(default_factory=list)
    other: list = field(default_factory=list)


Statement = Union[Command, Delay, Echo, Stop, Loop, If]


class _StopScript(Exception):
    pass


def parse(text: str, path: str = "<script>") -> list[Statement]:
    """Parse a command file into a list of statements."""
    root: list[Statement] = []
    # Open blocks: (statement, list being filled)
    stack: list[tuple[Optional[Statement], list]] = [(None, root)]

    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.strip()
        if (not line) or line.startswith("#"):
            continue
        try:
            words = shlex.split(line)
        except ValueError as err:
            raise ScriptError(path, number, str(err)) from None
        keyword, rest = words[0], words[1:]
        block = stack[-1][1]

        if keyword == "DELAY":
            try:
                seconds = float(rest[0]) if len(rest) == 1 else -1.0
            except ValueError:
                seconds = -1.0
            if seconds < 0:
                raise ScriptError(path, number, "DELAY takes seconds")
            block.append(Delay(number, seconds))
        elif keyword == "ECHO":
            block.append(Echo(number, line[len("ECHO"):].strip()))
        elif keyword == "STOP":
            block.append(Stop(number))
        elif keyword == "LOOP":
            if (len(rest) != 1) or (not rest[0].isdigit()):
                raise ScriptError(path, number, "LOOP takes a count")
            loop = Loop(number, int(rest[0]))
            block.append(loop)
            stack.append((loop, loop.body))
        elif keyword == "IF":
            if not rest:
                raise ScriptError(path, number, "IF takes a command")
            cond = If(number, rest)
            block.append(cond)
            stack.append((cond, cond.then))
        elif keyword == "ELSE":
            owner, current = stack[-1]
            if (not isinstance(owner, If)) or (current is owner.other):
                raise ScriptError(path, number, "ELSE without IF")
            stack[-1] = (owner, owner.other)
        elif keyword == "END":
            if len(stack) == 1:
                raise ScriptError(path, number, "END without LOOP or IF")
            stack.pop()
        else:
            block.append(Command(number, words))

    if len(stack) > 1:
        owner = stack[-1][0]
        raise ScriptError(path, owner.line, "no END for this block")
    return root


def execute(statements: list[Statement], run: Callable[[list[str]], None],
            path: str = "<script>", keep_going: bool = False,
            sleep: Callable[[float], None] = time.sleep,
            echo: Callable[[str], None] = print) -> int:
    """Run parsed statements.

    run(argv) runs one rtxctl command and raises CommandFailed (or any
    exception) when it fails. A failed command raises ScriptError, or with
    keep_going is reported through echo and the script goes on.

    Returns the number of failed commands.
    """
    failures = 0

    def block(body: list[Statement]) -> None:
        nonlocal failures
        for st in body:
            if isinstance(st, Command):
                try:
                    run(st.argv)
                except Exception as err:   # noqa: BLE001, any failure
                    if not keep_going:
                        raise ScriptError(path, st.line, str(err)) from err
                    failures += 1
                    echo(f"{path}:{st.line}: {err}")
            elif isinstance(st, Delay):
                sleep(st.seconds)
            elif isinstance(st, Echo):
                echo(st.text)
            elif isinstance(st, Stop):
                raise _StopScript()
            elif isinstance(st, Loop):
                for _ in range(st.count):
                    block(st.body)
            elif isinstance(st, If):
                try:
                    run(st.argv)
                    ok = True
                except Exception:          # noqa: BLE001, the condition
                    ok = False
                block(st.then if ok else st.other)

    try:
        block(statements)
    except _StopScript:
        pass
    return failures
