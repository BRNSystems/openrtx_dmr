#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write docs/guide/settings.md from the settings tables of the firmware.

The keys, ranges and sections come from openrtx/src/core/settings_table.c, the
menu places and texts from settings_help.c, the defaults from
settings_default.c. Run it after a change of one of them:

    python3 scripts/settings_doc.py            # write the page
    python3 scripts/settings_doc.py --check    # fail if it is out of date
"""

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CORE = ROOT / "openrtx/src/core"
INCLUDE = ROOT / "openrtx/include"
HWCONFIG = ROOT / "platform/targets/MD-UV3x0/hwconfig.h"
PAGE = ROOT / "docs/guide/settings.md"

# What the page describes: the Plus radio, with the parts of a modified one
TARGET = {
    "PLATFORM_MDUV3x0": "1",
    "PLATFORM_MDUV3x0P": "1",
    "CONFIG_MCU_AUDIO_MOD": "1",
}

# Settings that no menu of these radios has
NO_MENU = {
    "brightness": "No menu on these radios.",
    "contrast": "Not used: these displays have no contrast setting.",
}

# Settings the firmware stores but no longer reads
UNREAD = ("sql_level", "aprs_to", "aprs_text")

# Entries the menu calls otherwise than settings_help.c
LABELS = {
    "vox_level": "VOX (TX)",
    "fm_admit": "Busy ch.",
    "sstv_tx_mode": "SSTV TX",
    "script_tx": "May transmit",
    "script_boot": "At power-on",
    "script_tx_share": "Share",
    "script_tx_low_hz": "From MHz",
    "script_tx_high_hz": "To MHz",
}

# Remarks per menu place
PLACE_NOTES = {
    "Settings > M17": "Only in the `_mod` builds, for modified radios.",
    "Settings > Radio > Modem & debug": (
        "The entries that start with Dbg are hidden, except in builds with "
        "the experimental `CONFIG_M17_CHIP` or `CONFIG_YSF_CHIP` option. The "
        "M17 and YSF entries need a `_mod` build."
    ),
}

HEADER = """<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later

Written by scripts/settings_doc.py. Do not edit it by hand.
-->

# Settings reference

[Back to the guide](README.md)

This page lists every setting, grouped by its place in the menus. It is made
from the source code by `scripts/settings_doc.py`.

- **Key** is the name in `/config/settings.ini` on the radio and in
  `rtxctl.py config get` and `config set`. **Section** is its section in that
  file.
- **Values**: for a choice, the number is what the file holds and the text is
  what it means. The radio may show a shorter text.
- **Default** is the value after **Settings > Default Settings**.
- The table is for the MD-UV380/UV390 Plus. On the 5 W radios the two highest
  power levels are 4 W and 5 W instead of 5 W and 10 W, and the default of
  `pocsag_tx_shift_100hz` is 0.
- Hold `#` on an entry of a settings menu to read the same text on the radio.
"""


# A list of choices longer than this is not repeated for the next setting
LONG_LIST = 10


class DocError(Exception):
    """The source does not look as this script expects."""


def strip_comments(text):
    """Remove comments, but not what looks like one inside a string."""
    pattern = r'"(?:\\.|[^"\\])*"|/\*.*?\*/|//[^\n]*'
    return re.sub(
        pattern,
        lambda m: m.group(0) if m.group(0).startswith('"') else " ",
        text,
        flags=re.S,
    )


def split_args(text):
    """Split at the commas outside of brackets and strings."""
    parts, depth, current = [], 0, ""
    for token in re.findall(r'"(?:\\.|[^"\\])*"|.', text, flags=re.S):
        if token in "([{":
            depth += 1
        elif token in ")]}":
            depth -= 1
        if token == "," and depth == 0:
            parts.append(current.strip())
            current = ""
        else:
            current += token
    if current.strip():
        parts.append(current.strip())
    return parts


def closing(text, start):
    """Index after the bracket that closes the one at start."""
    depth = 0
    for m in re.finditer(r'"(?:\\.|[^"\\])*"|[(){}\[\]]', text[start:]):
        if m.group(0) in "([{":
            depth += 1
        elif m.group(0) in ")]}":
            depth -= 1
            if depth == 0:
                return start + m.end()
    raise DocError("unbalanced brackets")


class Source:
    """The constants of the headers, and what the preprocessor leaves."""

    def __init__(self):
        self.macros = dict(TARGET)
        self.functions = {}
        self.enums = {}
        self.sizes = {}

    def preprocess(self, path):
        """Lines of a file that are compiled; its macros are remembered."""
        text = strip_comments(path.read_text(encoding="utf-8"))
        text = text.replace("\\\n", " ")
        out, active = [], [True]
        taken = [True]
        for line in text.split("\n"):
            m = re.match(r"\s*#\s*(\w+)\s*(.*)", line)
            if m is None:
                if all(active):
                    out.append(line)
                continue
            word, rest = m.group(1), m.group(2).strip()
            if word in ("if", "ifdef", "ifndef"):
                value = all(active) and self.condition(word, rest)
                active.append(value)
                taken.append(value)
            elif word == "elif":
                active[-1] = False
                value = all(active) and self.condition("if", rest)
                active[-1] = value and not taken[-1]
                taken[-1] = taken[-1] or value
            elif word == "else":
                active[-1] = not taken[-1]
            elif word == "endif":
                active.pop()
                taken.pop()
            elif word == "define" and all(active):
                self.define(rest)
        return "\n".join(out)

    def condition(self, word, rest):
        if word in ("ifdef", "ifndef"):
            return (rest.split()[0] in self.macros) == (word == "ifdef")
        text = re.sub(
            r"defined\s*\(?\s*(\w+)\s*\)?",
            lambda m: str(int(m.group(1) in self.macros)),
            rest,
        )
        text = text.replace("&&", " and ").replace("||", " or ")
        text = re.sub(r"!(?!=)", " not ", text)
        text = re.sub(r"\b(?!and\b|or\b|not\b)[A-Za-z_]\w*", "0", text)
        try:
            return bool(eval(text, {"__builtins__": {}}))
        except (SyntaxError, TypeError, ZeroDivisionError):
            return False

    def define(self, rest):
        m = re.match(r"(\w+)\(([^)]*)\)\s*(.*)", rest)
        if m is not None:
            self.functions[m.group(1)] = (split_args(m.group(2)), m.group(3))
            return
        name, _, value = rest.partition(" ")
        self.macros.setdefault(name, value.strip())

    def collect(self, text):
        """Remember the constants of the enums of preprocessed text."""
        for m in re.finditer(r"\benum\s*(?:class\s+)?\w*[^{};()]*\{", text):
            end = closing(text, m.end() - 1)
            previous = None
            for item in split_args(text[m.end():end - 1]):
                name, _, value = item.partition("=")
                name = name.strip()
                if not value:
                    value = "0" if previous is None else f"({previous}) + 1"
                self.enums.setdefault(name, value.strip())
                previous = name

    def number(self, text):
        """Value of a constant expression."""
        text = re.sub(r"sizeof\(\(\(settings_t \*\)0\)->(\w+)\)",
                      r"FIELD_SIZE(\1)", text)
        text = re.sub(r"FIELD_SIZE\((\w+)\)",
                      lambda m: str(self.size(m.group(1))), text)
        text = re.sub(r"\((?:u?int\d+_t|size_t|int|unsigned)\)", "", text)
        text = re.sub(r"\b(0x[0-9A-Fa-f]+|\d+)[uUlL]+\b", r"\1", text)
        text = re.sub(
            r"\b(?!0x)[A-Za-z_]\w*", lambda m: self.constant(m.group(0)), text
        )
        text = re.sub(r"(?<!/)/(?!/)", "//", text)
        try:
            return int(eval(text, {"__builtins__": {}}))
        except (SyntaxError, TypeError, NameError) as err:
            raise DocError(f"cannot evaluate {text!r}") from err

    def constant(self, name):
        known = {"UINT8_MAX": 0xFF, "UINT16_MAX": 0xFFFF,
                 "UINT32_MAX": 0xFFFFFFFF, "true": 1, "false": 0}
        if name in known:
            return str(known[name])
        value = self.enums.get(name, self.macros.get(name))
        if value is None:
            raise DocError(f"unknown constant {name}")
        return f"({self.number(value)})"

    def size(self, field):
        if field not in self.sizes:
            raise DocError(f"unknown array {field} of settings_t")
        return self.number(self.sizes[field])

    def string(self, text):
        """Value of string literals and macros one after another."""
        out = ""
        for m in re.finditer(r'"((?:\\.|[^"\\])*)"|(\w+)', text):
            if m.group(2) is None:
                out += m.group(1).replace('\\"', '"')
            elif m.group(2) == "NULL":
                return None
            elif m.group(2) in self.macros:
                out += self.string(self.macros[m.group(2)]) or ""
            else:
                raise DocError(f"unknown text {m.group(2)}")
        return out

    def expand(self, text):
        """Expand the macros that stand for whole table entries."""
        for name in ("OOK_HELP", "OOK"):
            if name not in self.functions:
                continue
            params, body = self.functions[name]

            def replace(m, body=body, param=params[0]):
                text = re.sub(rf"##{param}##|#{param}\b",
                              lambda k: m.group(1) if k.group(0)[1] == "#"
                              else f'"{m.group(1)}"', body)
                return text

            text = re.sub(rf"\b{name}\((\d)\)", replace, text)
        return text


def table_entries(text, start):
    """The [SETTING_X] = value pairs of the array that starts at a pattern."""
    m = re.search(start, text)
    if m is None:
        raise DocError(f"no table {start!r}")
    begin = text.index("{", m.end() - 1)
    for item in split_args(text[begin + 1:closing(text, begin) - 1]):
        m = re.match(r"\[SETTING_(\w+)\]\s*=\s*(.*)", item, flags=re.S)
        if m is None:
            m = re.match(r"\[SETTING_NET_PAGE\((\w+)\)\]\s*=\s*(.*)", item,
                         flags=re.S)
        if m is not None:
            yield m.group(1), m.group(2)


def call(text):
    """Name and arguments of a macro call."""
    m = re.match(r"(\w+)\s*\(", text)
    if m is None:
        return None, []
    return m.group(1), split_args(text[m.end():closing(text, m.end() - 1) - 1])


def initializer(text):
    """The .field = value pairs of a designated initializer."""
    fields = {}
    for item in split_args(text.strip()[1:-1]):
        m = re.match(r"\.(\w+)\s*=\s*(.*)", item, flags=re.S)
        if m is not None:
            fields[m.group(1)] = m.group(2)
    return fields


def read_info(src, text):
    """Name, kind and limits of each setting, from settings_table.c."""
    infos = {}
    for sid, value in table_entries(text, r"\btable\[SETTING_COUNT\]\s*=\s*"):
        name, args = call(value)
        info = {"step": "1", "min": "0", "max": "0", "flags": ""}
        if name is None:
            info.update(initializer(value))
            info["kind"] = info["type"].replace("SETTING_", "")
        elif name in ("NUM", "STEP"):
            info.update(name=args[0], min=args[1], max=args[2], kind="INT")
            if name == "STEP":
                info["step"] = args[3]
        elif name == "FLAG":
            info.update(name=args[0], max="1", kind="INT")
        elif name == "UNUM":
            info.update(name=args[0], max=args[1], kind="UINT")
        elif name == "TEXT":
            info.update(name=args[0], max=args[1], kind="STRING")
        elif name == "RAW":
            info.update(name=args[0], kind="BYTES", flags=args[2])
        else:
            raise DocError(f"unknown entry {name} of SETTING_{sid}")
        info["name"] = src.string(info["name"])
        infos[sid] = info
    return infos


def read_help(src, text):
    """Place, text and choices of each setting, from settings_help.c."""
    helps = {}
    for sid, value in table_entries(text, r"\bhelp\[SETTING_COUNT\]\s*=\s*"):
        _, args = call(value)
        helps[sid] = [src.string(arg) for arg in args]
    return helps


def read_fields(src, text):
    """The settings_t field, or array element, that holds each setting."""
    fields = {}
    for case, field in re.findall(
        r"if \(id == SETTING_(\w+)\)\s*return s->(\w+);", text
    ):
        fields[case] = field
    for case, field in re.findall(
        r"case SETTING_(\w+):\s*return (?:\(const uint8_t \*\))?s->(\w+);",
        text
    ):
        fields.setdefault(case, field)
    for prefix, array in (("SCAN_LISTEN_", "scanListen"),
                          ("THEME_", "themeCustom")):
        names = [n for n in src.enums if n.startswith("SETTING_" + prefix)]
        for i, name in enumerate(names):
            fields[name[len("SETTING_"):]] = f"{array}[{i}]"
    # Bits of one field, all off
    for name in src.enums:
        if name.startswith("NET_PAGE_"):
            fields[name] = "netPages"
    # The setting that getField() leaves to its default case
    fields["REC_MIN_FREE"] = "recMinFree"
    return fields


def read_sections(text):
    """The section of settings.ini each name prefix belongs to."""
    begin = text.index("sectionRules[] =")
    rules = text[begin:closing(text, text.index("{", begin))]
    return re.findall(r'\{\s*"(\w+)",\s*SECTION_(\w+)\s*\}', rules)


def section_of(rules, name):
    for prefix, section in rules:
        if name.startswith(prefix):
            return section.lower()
    return "radio"


def default_of(src, info, field, defaults):
    """Default value: a string, a number, or None where there is none."""
    m = re.match(r"(\w+)\[(\d+)\]", field)
    if m is not None:
        return src.number(split_args(defaults[m.group(1)][1:-1])
                          [int(m.group(2))])
    if field not in defaults:
        raise DocError(f"no default of {field}")
    if info["kind"] == "STRING":
        return src.string(defaults[field])
    return src.number(defaults[field])


def values_of(src, info, choices, listed):
    """The values cell of the table; a long list is written only once."""
    if info["kind"] == "BYTES":
        return "raw data"
    if info["kind"] == "STRING":
        size = src.number(info["max"]) - 1
        if "SETTING_DIGITS" not in info["flags"]:
            return f"text, up to {size} characters"
        least = src.number(info["min"])
        return (f"{size} digits" if least == size
                else f"{least} to {size} digits")
    low = src.number(info["min"])
    if choices is not None:
        if listed.setdefault(choices, info["name"]) != info["name"]:
            if choices.count("|") >= LONG_LIST:
                return f"as `{listed[choices]}`"
        return "<br>".join(f"{low + i} = {name}"
                           for i, name in enumerate(choices.split("|")))
    if info["name"] == "pocsag_baud":
        return "512, 1200, 2400"
    step = src.number(info["step"])
    text = f"{low} to {src.number(info['max'])}"
    return text if step == 1 else f"{text}, in steps of {step}"


def default_cell(src, info, value, choices):
    if value is None:
        return "-"
    if info["kind"] == "STRING":
        return f"`{value}`" if value else "empty"
    if choices is not None:
        index = value - src.number(info["min"])
        return f"{value} = {choices.split('|')[index]}"
    return str(value)


def cell(text):
    """Escape what a Markdown table would take as markup."""
    return text.replace("|", "\\|").replace("*", "\\*")


def build_page():
    src = Source()
    src.preprocess(HWCONFIG)
    for path in sorted(INCLUDE.rglob("*.h")):
        text = src.preprocess(path)
        src.collect(text)
        if path.name == "settings.h":
            src.sizes = dict(re.findall(r"\bchar\s+(\w+)\[([^\]]+)\];", text))

    text = src.preprocess(CORE / "settings_table.c")
    src.collect(text)
    fields = read_fields(src, text)
    rules = read_sections(text)
    infos = read_info(src, src.expand(text))
    helps = read_help(src, src.expand(
        src.preprocess(CORE / "settings_help.c")))
    text = src.preprocess(CORE / "settings_default.c")
    begin = text.index("{", text.index("default_settings"))
    defaults = initializer(text[begin:closing(text, begin)])

    missing = set(infos) ^ set(helps)
    if missing:
        raise DocError(f"without a description: {sorted(missing)}")

    groups, others, unused, listed = {}, [], [], {}
    for sid, (where, text, choices) in helps.items():
        info = infos[sid]
        name = info["name"]
        if text.startswith("Unused") or (name in UNREAD):
            unused.append(name)
            continue
        value = None
        if info["kind"] != "BYTES":
            value = default_of(src, info, fields[sid], defaults)
        place, _, label = (where or "").rpartition(" > ")
        note = text
        if "SETTING_BOOT" in info["flags"]:
            note += " Takes effect at the next start."
        row = [f"`{name}`", section_of(rules, name),
               cell(values_of(src, info, choices, listed)),
               cell(default_cell(src, info, value, choices)), cell(note)]
        if name in NO_MENU:
            row[4] += " " + NO_MENU[name]
            others.append(["-"] + row)
        elif place.startswith(("Settings", "Messages", "Tools", "Games")):
            groups.setdefault(place, []).append(
                [cell(LABELS.get(name, label))] + row)
        else:
            others.append([cell(where or "-")] + row)

    count = sum(len(rows) for rows in groups.values()) + len(others)
    lines = [HEADER, f"There are {count} settings in use.", ""]
    for place in groups:
        anchor = re.sub(r"[^\w\- ]", "", place.lower()).replace(" ", "-")
        lines.append(f"- [{place}](#{anchor})")
    lines += ["- [Set elsewhere](#set-elsewhere)", "- [Unused](#unused)", ""]

    head = ["| Entry | Key | Section | Values | Default | Meaning |",
            "|---|---|---|---|---|---|"]
    for place, rows in groups.items():
        lines += [f"## {place}", ""]
        if place in PLACE_NOTES:
            lines += [PLACE_NOTES[place], ""]
        lines += head + ["| " + " | ".join(row) + " |" for row in rows] + [""]
    lines += ["## Set elsewhere", "",
              "These have no entry in a settings menu. Change them where the "
              "first column\nsays, in the file, or with `rtxctl.py config "
              "set`.", ""]
    lines += [head[0].replace("Entry", "Where"), head[1]]
    lines += ["| " + " | ".join(row) + " |" for row in others] + [""]
    lines += ["## Unused", "",
              "Kept only so that old settings files still load: "
              + ", ".join(f"`{name}`" for name in unused) + ".", ""]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(
        description="Write the settings reference of the guide from the source."
    )
    parser.add_argument("--check", action="store_true",
                        help="write nothing, fail if the page is out of date")
    args = parser.parse_args()

    try:
        page = build_page()
    except DocError as err:
        print(f"Error: {err}", file=sys.stderr)
        return 1

    if not args.check:
        PAGE.write_text(page, encoding="utf-8")
        return 0

    if not PAGE.exists() or (PAGE.read_text(encoding="utf-8") != page):
        print(f"{PAGE.relative_to(ROOT)} is out of date: run "
              "python3 scripts/settings_doc.py", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
