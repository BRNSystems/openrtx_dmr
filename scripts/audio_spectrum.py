#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""
Print the spectrum of noise recorded from the radio's USB sound card, to see
the bandwidth of the received audio:

    rtxctl.py squelch -- -127
    arecord -D hw:2,0 -f S16_LE -r 8000 -c 1 -d 12 noise.wav
    audio_spectrum.py noise.wav

Levels are in dB against 1 kHz: as recorded, and with a de-emphasis of
6 dB an octave taken out, which leaves the filters. Set the squelch back
afterwards.
"""

import argparse
import wave

import numpy as np

POINTS_HZ = (280, 300, 350, 400, 600, 1000, 1500, 2000, 2500, 2800, 3000,
             3200, 3400, 3600, 3800)
HALF_WIDTH_HZ = 15  # Each level is the mean this far to both sides
SKIP_S = 1  # The start of a recording may be silent
CLIPPED = 32700


def read_wav(path):
    """Return the samples of a 16-bit mono WAV, without its start, and rate."""
    with wave.open(path) as wav:
        if (wav.getsampwidth() != 2) or (wav.getnchannels() != 1):
            raise SystemExit(f"{path}: not 16-bit mono")
        rate = wav.getframerate()
        data = wav.readframes(wav.getnframes())
    samples = np.frombuffer(data, "<i2").astype(float)[SKIP_S * rate:]
    if len(samples) < rate:
        raise SystemExit(f"{path}: shorter than {SKIP_S + 1} s")
    return samples, rate


def levels(samples, rate):
    """Return the level in dB against 1 kHz at each of POINTS_HZ."""
    power = np.abs(np.fft.rfft(samples)) ** 2
    freqs = np.fft.rfftfreq(len(samples), 1 / rate)

    def level(hz):
        return 10 * np.log10(power[np.abs(freqs - hz) <= HALF_WIDTH_HZ].mean())

    return [level(hz) - level(1000) for hz in POINTS_HZ]


def main():
    """Print a table for each recording."""
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("wav", nargs="+")
    for path in parser.parse_args().wav:
        samples, rate = read_wav(path)
        clipped = 100 * np.mean(np.abs(samples) >= CLIPPED)
        print(f"{path}: {clipped:.2f} % clipped")
        print("    Hz  recorded  filters")
        for hz, db in zip(POINTS_HZ, levels(samples, rate)):
            print(f"{hz:6}  {db:8.1f}  {db + 20 * np.log10(hz / 1000):7.1f}")


if __name__ == "__main__":
    main()
