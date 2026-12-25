#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Write an emulator audio input, 1 s at 8 kHz: emu_tone.py [rx|mic]
#   rx (default): /tmp/baseband.raw, the RX audio, 440 Hz
#   mic: /tmp/mic.raw, the microphone, 880 Hz
import math, struct, sys

INPUTS = {"rx": ("/tmp/baseband.raw", 440), "mic": ("/tmp/mic.raw", 880)}

path, hz = INPUTS[sys.argv[1] if len(sys.argv) > 1 else "rx"]
with open(path, "wb") as f:
    f.write(b"".join(struct.pack("<h", int(8000 * math.sin(
        2 * math.pi * hz * n / 8000))) for n in range(8000)))
