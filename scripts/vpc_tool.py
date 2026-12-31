#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Inspect voiceprompts.vpc and add clips for new UI strings.

The file, read by openrtx/src/core/voicePrompts.c, is an 8-byte header
(magic 'VP', version 0x1000), a table of 350 little-endian 32-bit offsets
into the data, then Codec2 3200 frames (8 bytes per 20 ms). Entry i spans
offsets i to i + 1: first the prompts of enum voicePrompt, then one clip
per field of stringsTable_t, then the language's voice name.

Appending a string to stringsTable_t moves the voice name down by one, so
the file must gain a clip for every new string. `sync` does that: it reads
both headers, finds the strings the file has no clip for, speaks their
English text (espeak-ng, sox, c2enc) and inserts the clips before the voice
name. Examples:

    vpc_tool.py info voiceprompts.vpc
    vpc_tool.py sync voiceprompts.vpc
    vpc_tool.py sync voiceprompts.vpc --dry-run

`words` makes /voice/words.vpw of the radio's file system, the words the
radio reads help texts aloud with (docs/specs/read-aloud.md), one clip each:

    vpc_tool.py words words.vpw
    rtxctl.py put words.vpw /voice/words.vpw (or rtxctl.py voice)
"""

import argparse
import binascii
import re
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

MAGIC = 0x5056
VERSION = 0x1000
TOC_SIZE = 350
HEADER_SIZE = 8 + 4 * TOC_SIZE
FRAME_BYTES = 8  # Codec2 3200: 64 bits per 20 ms frame
C2_HEADER_SIZE = 7  # of a .c2 file; each clip of the .vpc keeps its own

# Word file, openrtx/src/core/voice_words.c
WORDS_MAGIC = 0x4457564F
WORDS_VERSION = 1
WORD_SIZE = 20
WORDS_HEADER = "<IHHI"  # then its CRC and a reserved 16-bit 0
WORDS_RECORD = f"<II{WORD_SIZE}s"
NUMBER_MAX = 100

ROOT = Path(__file__).resolve().parent.parent
VP_HEADER = ROOT / "openrtx/include/core/voicePrompts.h"
STRINGS_HEADER = ROOT / "openrtx/include/ui/ui_strings.h"
ENGLISH_HEADER = ROOT / "openrtx/include/ui/EnglishStrings.h"

# Where the texts of the help pages are
TEXT_SOURCES = (
    ROOT / "openrtx/src/core/settings_help.c",
    ROOT / "openrtx/src/ui/default/ui_help.c",
    ROOT / "openrtx/src/ui/default/ui_menu_help.c",
    ENGLISH_HEADER,
)

# Said otherwise than written; a word with no vowel is said letter by letter
SPOKEN = {
    "rpt1": "R P T 1",
    "rpt2": "R P T 2",
    "aprs": "A P R S",
    "ae": "A E",
    "apc": "A P C",
    "backlight": "back light",
    "db": "decibels",
    "dbfs": "decibels full scale",
    "dbm": "D B M",
    "eea": "E E A",
    "esc": "escape",
    "hz": "hertz",
    "iaru": "I A R U",
    "id": "I D",
    "ids": "I Ds",
    "khz": "kilohertz",
    "lsb": "L S B",
    "m17": "M seventeen",
    "mhz": "megahertz",
    "mic": "mike",
    "moni": "monny",
    "ms": "milliseconds",
    "mw": "milliwatts",
    "ook": "O O K",
    "pocsag": "pock sag",
    "ric": "R I C",
    "rics": "R I Cs",
    "rtty": "R T T Y",
    "uhf": "U H F",
    "usb": "U S B",
    "utm": "U T M",
    "vs": "versus",
    "w": "watts",
}


def read_vpc(data: bytes) -> list:
    """Split a voice prompt file into its clips, in entry order."""
    if len(data) < HEADER_SIZE:
        raise ValueError("file shorter than its header")
    magic, version = struct.unpack_from("<II", data, 0)
    if (magic != MAGIC) or (version != VERSION):
        raise ValueError(f"bad header: magic {magic:#x} version {version:#x}")

    toc = struct.unpack_from(f"<{TOC_SIZE}I", data, 8)
    body = data[HEADER_SIZE:]
    # The table ends at the last offset that is the end of the data; the
    # entries after it are zero
    count = 0
    for i in range(1, TOC_SIZE):
        if toc[i] == 0:
            break
        if toc[i] < toc[i - 1]:
            raise ValueError(f"offset {i} goes backwards")
        count = i
    if toc[count] != len(body):
        raise ValueError(f"last offset {toc[count]} is not the data size "
                         f"{len(body)}")
    return [body[toc[i]:toc[i + 1]] for i in range(count)]


def write_vpc(clips: list) -> bytes:
    """Build a voice prompt file from clips, in entry order."""
    if len(clips) + 1 > TOC_SIZE:
        raise ValueError(f"{len(clips)} clips do not fit the "
                         f"{TOC_SIZE}-entry table")
    toc = [0] * TOC_SIZE
    offset = 0
    for i, clip in enumerate(clips):
        toc[i] = offset
        offset += len(clip)
    toc[len(clips)] = offset
    return (struct.pack("<II", MAGIC, VERSION)
            + struct.pack(f"<{TOC_SIZE}I", *toc) + b"".join(clips))


def prompt_count(text: str) -> int:
    """Number of enumerators before NUM_VOICE_PROMPTS in enum voicePrompt."""
    block = re.search(r"enum\s+voicePrompt\s*\{(.*?)NUM_VOICE_PROMPTS",
                      text, re.S)
    if block is None:
        raise ValueError("enum voicePrompt not found")
    body = re.sub(r"//[^\n]*|/\*.*?\*/", "", block.group(1), flags=re.S)
    return len(re.findall(r"\b[A-Za-z_]\w*\b(?:\s*=[^,]*)?\s*,", body))


def string_fields(text: str) -> list:
    """Field names of stringsTable_t, in order."""
    block = re.search(r"typedef\s+struct\s*\{(.*?)\}\s*stringsTable_t",
                      text, re.S)
    if block is None:
        raise ValueError("stringsTable_t not found")
    body = re.sub(r"//[^\n]*|/\*.*?\*/", "", block.group(1), flags=re.S)
    return re.findall(r"const\s+char\s*\*\s*(\w+)\s*;", body)


def string_values(text: str) -> dict:
    """Field name to text, from a language table's designated initializers."""
    return dict(re.findall(r'\.(\w+)\s*=\s*"((?:[^"\\]|\\.)*)"', text))


def speak(text: str, voice: str, trim: bool = False) -> bytes:
    """A .c2 file, Codec2 3200, of text spoken by espeak-ng; trim: without
    the silence around it."""
    silence = ["silence", "1", "0.01", "0.5%", "reverse"] * 2 if trim else []
    with tempfile.TemporaryDirectory() as tmp:
        wav = Path(tmp) / "speech.wav"
        raw = Path(tmp) / "speech.raw"
        c2 = Path(tmp) / "speech.c2"
        subprocess.run(["espeak-ng", "-v", voice, "-w", str(wav), text],
                       check=True)
        # 8 kHz mono 16-bit, peak at -6 dBFS (which matches the loudness of
        # existing clips), 50 ms of silence at the end
        subprocess.run(["sox", str(wav), "-r", "8000", "-c", "1", "-b", "16",
                        "-e", "signed-integer", "-t", "raw", str(raw),
                        "gain", "-n", "-6", *silence, "pad", "0", "0.05"],
                       check=True)
        subprocess.run(["c2enc", "3200", str(raw), str(c2)], check=True)
        data = c2.read_bytes()
    # c2enc drops a partial last frame: the header, then whole frames
    if (len(data) - C2_HEADER_SIZE) % FRAME_BYTES != 0:
        raise ValueError(f"c2enc wrote {len(data)} bytes for \"{text}\"")
    return data


def read_text(source: str) -> str:
    """The texts of a C source: its string literals, adjacent ones joined."""
    source = re.sub(r"(?m)^#include.*$", "", source)
    source = re.sub(r'"\s*\n\s*"', "", source.replace("\\\n", "\n"))
    literals = re.findall(r'"((?:[^"\\\n]|\\.)*)"', source)
    return "\n".join(re.sub(r"\\.", " ", text) for text in literals)


def words_of(text: str) -> set:
    """Words of a text as wordLength() of voicePrompts.c splits it."""
    found = re.findall(r"[A-Za-z0-9]+(?:'[A-Za-z0-9]+)*", text)
    return {word.lower() for word in found}


def vocabulary() -> list:
    """Every word of the help texts and the menus, and small numbers."""
    words = {str(n) for n in range(NUMBER_MAX + 1)}
    for path in TEXT_SOURCES:
        words |= words_of(read_text(path.read_text()))
    # The rest is spelled by the radio
    return sorted(word for word in words if len(word) <= WORD_SIZE)


def spoken(word: str) -> str:
    """What the speech synthesizer is given for a word."""
    if word in SPOKEN:
        return SPOKEN[word]
    value = re.fullmatch(r"([0-9]+)([a-z]+)", word)
    if value and (value[2] in SPOKEN):
        return f"{value[1]} {SPOKEN[value[2]]}"
    if word.isalpha() and not re.search("[aeiouy]", word):
        return " ".join(word.upper())
    return word


def write_words(clips: dict) -> bytes:
    """Build a word file from clips by word, without .c2 headers."""
    # strcmp order: the radio compares bytes
    names = sorted(clips, key=lambda word: word.encode("ascii"))
    head = struct.pack(WORDS_HEADER, WORDS_MAGIC, WORDS_VERSION,
                       struct.calcsize(WORDS_RECORD), len(names))
    out = bytearray(head + struct.pack("<HH", binascii.crc_hqx(head, 0), 0))
    offset = len(out) + (len(names) * struct.calcsize(WORDS_RECORD))
    for name in names:
        if len(name) > WORD_SIZE:
            raise ValueError(f"word too long: {name}")
        out += struct.pack(WORDS_RECORD, offset, len(clips[name]),
                           name.encode("ascii"))
        offset += len(clips[name])
    return bytes(out) + b"".join(clips[name] for name in names)


def cmd_info(args) -> int:
    clips = read_vpc(Path(args.file).read_bytes())
    prompts = prompt_count(VP_HEADER.read_text())
    fields = string_fields(STRINGS_HEADER.read_text())
    expected = prompts + len(fields) + 1
    print(f"entries: {len(clips)} (prompts {prompts}, strings in the file "
          f"{len(clips) - prompts - 1}, voice name)")
    print(f"the firmware expects {expected}: prompts {prompts}, strings "
          f"{len(fields)}, voice name")
    if args.verbose:
        for i, clip in enumerate(clips):
            print(f"{i:4d} {len(clip) // FRAME_BYTES * 20:6d} ms")
    return 0 if len(clips) == expected else 1


def cmd_sync(args) -> int:
    path = Path(args.file)
    clips = read_vpc(path.read_bytes())
    prompts = prompt_count(VP_HEADER.read_text())
    fields = string_fields(STRINGS_HEADER.read_text())
    english = string_values(ENGLISH_HEADER.read_text())

    have = len(clips) - prompts - 1
    if have < 0:
        print("Error: the file has fewer entries than the prompts")
        return -1
    if have > len(fields):
        print(f"Error: the file has {have} strings, the table "
              f"{len(fields)}: was a string removed?")
        return -1
    if have == len(fields):
        print("Up to date")
        return 0

    missing = fields[have:]
    voiceName = clips[-1]
    newClips = []
    for name in missing:
        if name not in english:
            print(f"Error: {name} has no English text")
            return -1
        print(f"{prompts + have + len(newClips):4d} {name}: "
              f"\"{english[name]}\"")
        if not args.dry_run:
            newClips.append(speak(english[name], args.voice))
        else:
            newClips.append(b"")

    if args.dry_run:
        return 0
    path.write_bytes(write_vpc(clips[:-1] + newClips + [voiceName]))
    print(f"Added {len(missing)} clips; voice name now entry "
          f"{prompts + len(fields)}")
    return 0


def cmd_words(args) -> int:
    words = vocabulary()
    if args.dry_run:
        print("\n".join(words))
        return 0

    with ThreadPoolExecutor() as pool:
        clips = pool.map(lambda word: speak(spoken(word), args.voice, True),
                         words)
        data = write_words({word: clip[C2_HEADER_SIZE:]
                            for word, clip in zip(words, clips)})
    Path(args.file).write_bytes(data)
    print(f"{len(words)} words, {len(data)} bytes to {args.file}")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("info", help="entries in the file against the headers")
    p.add_argument("file")
    p.add_argument("-v", "--verbose", action="store_true",
                   help="list each entry's length")
    p.set_defaults(func=cmd_info)

    p = sub.add_parser("sync", help="add clips for strings the file lacks")
    p.add_argument("file")
    p.add_argument("--voice", default="en-us", help="espeak-ng voice")
    p.add_argument("--dry-run", action="store_true",
                   help="list the strings to add, change nothing")
    p.set_defaults(func=cmd_sync)

    p = sub.add_parser("words", help="make the word file the radio reads "
                       "texts aloud with")
    p.add_argument("file")
    p.add_argument("--voice", default="en-us", help="espeak-ng voice")
    p.add_argument("--dry-run", action="store_true",
                   help="list the words, write nothing")
    p.set_defaults(func=cmd_words)
    return parser


def main() -> int:
    args = build_parser().parse_args()
    try:
        return args.func(args)
    except (ValueError, OSError, subprocess.CalledProcessError) as e:
        print(f"Error: {e}")
        return -1


if __name__ == "__main__":
    sys.exit(main())
