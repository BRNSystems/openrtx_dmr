#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make the test picture and the sample recording of the demo.

  scripts/demo/make_media.py

Both are computed here and nothing in them comes from elsewhere. The picture
is a BMP as the radio saves its SSTV pictures (docs/specs/sstv-save.md), the
sound a WAV with mu-law samples (docs/specs/audio-formats.md).
"""

import math
import struct
from pathlib import Path

VOLUME = Path(__file__).resolve().parent / "volume"
WIDTH, HEIGHT = 160, 128
RATE = 8000

BARS = ((255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0),
        (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0))
DARK = (16, 24, 48)
WHITE = (255, 255, 255)
AMBER = (255, 176, 0)

# Letters of 5 x 7 points, a number for each row, the left point highest
GLYPHS = {
    "O": (14, 17, 17, 17, 17, 17, 14), "P": (30, 17, 17, 30, 16, 16, 16),
    "E": (31, 16, 16, 30, 16, 16, 31), "N": (17, 25, 21, 19, 17, 17, 17),
    "R": (30, 17, 17, 30, 20, 18, 17), "T": (31, 4, 4, 4, 4, 4, 4),
    "X": (17, 17, 10, 4, 10, 17, 17), "S": (15, 16, 16, 14, 1, 1, 30),
    "V": (17, 17, 17, 17, 17, 10, 4), "D": (30, 17, 17, 17, 17, 17, 30),
    "M": (17, 27, 21, 21, 17, 17, 17), " ": (0,) * 7,
}


def draw_text(rows, text, top, scale, colour):
    left = (WIDTH - (len(text) * 6 - 1) * scale) // 2
    for index, letter in enumerate(text):
        for y in range(7 * scale):
            bits = GLYPHS[letter][y // scale]
            for x in range(5 * scale):
                if bits & (16 >> (x // scale)):
                    rows[top + y][left + index * 6 * scale + x] = colour


def picture():
    """Colour bars, a grey wedge, the name, and circles that show whether
    lines are late."""
    rows = [[DARK] * WIDTH for _ in range(HEIGHT)]
    for y in range(36):
        for x in range(WIDTH):
            rows[y][x] = BARS[x * len(BARS) // WIDTH]
    for y in range(36, 46):
        for x in range(WIDTH):
            rows[y][x] = (x * 255 // (WIDTH - 1),) * 3
    draw_text(rows, "OPENRTX", 54, 3, WHITE)
    draw_text(rows, "SSTV DEMO", 82, 2, AMBER)
    for angle in range(0, 3600):
        for radius in (8, 12):
            for centre in (20, WIDTH - 20):
                x = centre + radius * math.cos(math.radians(angle / 10))
                y = 112 + radius * math.sin(math.radians(angle / 10))
                rows[round(y)][round(x)] = WHITE
    for x in range(40, WIDTH - 40):
        rows[112][x] = AMBER if x // 4 % 2 else WHITE
    return rows


def bmp(rows):
    data = b"".join(
        struct.pack("<H", (r >> 3) << 11 | (g >> 2) << 5 | b >> 3)
        for row in rows for r, g, b in row)
    head = struct.pack("<2sIII", b"BM", 66 + len(data), 0, 66)
    info = struct.pack("<IiiHHIIiiII", 40, WIDTH, -HEIGHT, 1, 16, 3,
                       len(data), 2835, 2835, 0, 0)
    return head + info + struct.pack("<III", 0xF800, 0x07E0, 0x001F) + data


def ulaw(sample):
    """A 16-bit sample as G.711 mu-law, inverted as the standard has it."""
    sign = 0x80 if sample < 0 else 0
    level = min(abs(sample), 32635) + 132
    exponent = level.bit_length() - 8
    return ~(sign | exponent << 4 | level >> exponent + 3 & 0x0F) & 0xFF


def sound():
    """A row of tones up and down, then a chord that fades."""
    samples = []

    def tone(pitches, seconds, fade=False):
        count = int(seconds * RATE)
        for i in range(count):
            # Soft ends, so that nothing clicks
            edge = min(1.0, i / 80, (count - i) / 80)
            edge *= 1 - i / count if fade else 1
            wave = sum(math.sin(2 * math.pi * hz * i / RATE) for hz in pitches)
            samples.append(round(9000 * edge * wave / len(pitches)))

    scale = (523, 587, 659, 784, 880, 1047)
    for hz in scale + scale[-2::-1]:
        tone((hz,), 0.16)
    tone((523, 659, 784), 1.2, fade=True)
    return bytes(ulaw(s) for s in samples)


def wav(data):
    fmt = struct.pack("<HHIIHHH", 7, 1, RATE, RATE, 1, 8, 0)
    fact = struct.pack("<I", len(data))
    data += b"\xff" * (len(data) & 1)
    chunks = b"".join(name + struct.pack("<I", len(body)) + body
                      for name, body in ((b"fmt ", fmt), (b"fact", fact),
                                         (b"data", data)))
    return b"RIFF" + struct.pack("<I", 4 + len(chunks)) + b"WAVE" + chunks


def main():
    for path, data in (("sstv/00000_demo.bmp", bmp(picture())),
                       ("rec/demo_tones.wav", wav(sound()))):
        (VOLUME / path).write_bytes(data)
        print(f"{path}: {len(data)} bytes")


if __name__ == "__main__":
    main()
