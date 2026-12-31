#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write test signals for the receive-only decoders as WAV files.

    gen_signals.py dsc --out dsc.wav                 # distress alert
    gen_signals.py dsc --kind test --out dsc.wav     # test call
    gen_signals.py atis --out atis.wav               # ship identification

Each signal is made from its published description alone (docs/specs/), not
from the firmware, so that a mistake in the firmware shows.

THE REAL FREQUENCIES ARE FOR DISTRESS. Sending any of the marine and beacon
signals there (156.525 MHz, 406.0 to 406.1 MHz) is a false alarm and a crime.
This script cannot transmit: it only writes a file, and the identities in it
are ones that are never given out. Listen to them over a cable, or send them
in the 433 MHz ISM band with "sdr_test.py fm-tx", which refuses every other
band. The command for each file is printed.
"""

import argparse
import sys
import wave

import numpy as np

RATE = 48000  # Samples a second of the files


# -- Marine DSC (ITU-R M.493-16, annex 1) and ATIS (ETSI EN 300 698, annex B)

DSC_BAUD = 1200
DSC_Y, DSC_B = 1300.0, 2100.0  # Hz: a 1 is the lower tone (1.3.2, 1.4)
DSC_NONE = 126
DSC_NATURES = {"fire": 100, "flooding": 101, "collision": 102,
               "grounding": 103, "listing": 104, "sinking": 105,
               "adrift": 106, "undesignated": 107, "abandoning": 108,
               "piracy": 109, "overboard": 110}


def dsc_bits(symbol: int) -> list:
    """Ten bits of a symbol (table A1-1): value low bit first, then the
    number of zeros in it, high bit first."""
    info = [(symbol >> i) & 1 for i in range(7)]
    zeros = info.count(0)
    return info + [(zeros >> i) & 1 for i in (2, 1, 0)]


def dsc_id(digits: str) -> list:
    """An identity: pairs of digits; one of 9 digits gets a 0 after it (5.2)."""
    digits = digits.ljust(10, "0")
    return [int(digits[i:i + 2]) for i in range(0, 10, 2)]


def dsc_position(lat: float, lon: float) -> list:
    """Quadrant, DDMM, DDDMM (8.1.2)."""
    quadrant = (2 if lat < 0 else 0) + (1 if lon < 0 else 0)
    la, lo = round(abs(lat) * 60), round(abs(lon) * 60)
    text = f"{quadrant}{la // 60:02}{la % 60:02}{lo // 60:03}{lo % 60:02}"
    return [int(text[i:i + 2]) for i in range(0, 10, 2)]


def dsc_sequence(format_: int, body: list, end: int) -> list:
    """All symbols in the order they are sent (figure A1-1, 3.2, 9, 10)."""
    check = format_ ^ end
    for symbol in body:
        check ^= symbol
    info = [format_, format_] + body + [end, check]
    first = [125] * 6 + info + [end, end]
    second = list(range(111, 103, -1)) + info
    return [s for pair in zip(first, second) for s in pair]


def dsc_audio(symbols: list) -> np.ndarray:
    """Two tones with a continuous phase, after 20 bits of dots (3.4.2), the
    higher one stronger: phase modulation (1.3.2)."""
    bits = [i % 2 for i in range(20)]
    for symbol in symbols:
        bits += dsc_bits(symbol)
    n = np.arange(int(len(bits) * RATE / DSC_BAUD))
    bit = np.asarray(bits)[(n * DSC_BAUD // RATE)]
    tone = np.where(bit, DSC_Y, DSC_B)
    return np.sin(2 * np.pi * np.cumsum(tone) / RATE) * tone / DSC_B


def test_mmsi(text: str) -> str:
    """Only identities that no ship can have: country 000 is not given out."""
    if len(text) != 9 or not text.isdigit() or not text.startswith("000"):
        raise argparse.ArgumentTypeError("a test identity is 000 and 6 digits")
    return text


def cmd_dsc(args) -> tuple:
    me = dsc_id(args.mmsi)
    where = [99] * 5 if args.no_position else dsc_position(args.lat, args.lon)
    distress = [DSC_NATURES[args.nature]] + where
    distress += [int(args.time[:2]), int(args.time[2:]), 100]
    calls = {
        # Tables A1-4.1, 4.2 (self-cancel), 4.3 (all ships), 4.7, 4.5
        "distress": (112, me + distress, 127),
        "cancel": (116, [112] + me + [110] + me + distress, 127),
        "relay": (116, [112] + me + [112] + dsc_id(args.to) + distress, 127),
        "test": (120, dsc_id(args.to) + [108] + me + [118] + [DSC_NONE] * 7,
                 117),
        "safety": (116, [108] + me + [100, DSC_NONE, 90, 0, args.channel]
                   + [DSC_NONE] * 3, 127),
    }
    call = dsc_audio(dsc_sequence(*calls[args.kind]))
    # A distress alert is sent five times without a pause (11.1)
    return np.tile(call, 5 if args.kind == "distress" else 1), 4200  # Index 2 (1.3.2)


def cmd_atis(args) -> tuple:
    if not args.id.startswith("9000"):
        raise SystemExit("Error: a test identity is 9000 and 6 digits")
    speech = 0.5 * np.sin(2 * np.pi * 700 * np.arange(RATE) / RATE)
    code = dsc_audio(dsc_sequence(121, dsc_id(args.id), 127))
    # At the end of the over (B.1.1), modulation index 1 (B.1.3)
    return np.concatenate([speech, code]), 2100


def write(path: str, signal: np.ndarray, rate: int) -> None:
    """A mono 16-bit WAV file, resampled from RATE, with a quiet carrier
    before and after it."""
    quiet = np.zeros(RATE // 2)
    signal = np.concatenate([quiet, signal, quiet])
    if rate != RATE:
        t = np.arange(int(len(signal) * rate / RATE)) * RATE / rate
        signal = np.interp(t, np.arange(len(signal)), signal)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes((np.clip(signal, -1, 1) * 32767).astype("<i2").tobytes())


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    def signal(name: str, func, help_: str) -> argparse.ArgumentParser:
        p = sub.add_parser(name, help=help_)
        p.add_argument("--out", required=True, help="WAV file to write")
        p.add_argument("--rate", type=int, default=RATE,
                       help="samples a second")
        p.add_argument("--noise", type=float, default=0.0,
                       help="noise added, part of full scale")
        p.set_defaults(func=func)
        return p

    p = signal("dsc", cmd_dsc, "digital selective call of the marine VHF band")
    p.add_argument("--kind", default="distress",
                   choices=("distress", "cancel", "relay", "test", "safety"))
    p.add_argument("--mmsi", type=test_mmsi, default="000123456")
    p.add_argument("--to", type=test_mmsi, default="000654321",
                   help="station called, or the one in distress in a relay")
    p.add_argument("--nature", choices=DSC_NATURES, default="undesignated")
    p.add_argument("--lat", type=float, default=50.0833)
    p.add_argument("--lon", type=float, default=14.4167)
    p.add_argument("--no-position", action="store_true")
    p.add_argument("--time", default="1234", help="HHMM, UTC")
    p.add_argument("--channel", type=int, default=16)

    p = signal("atis", cmd_atis, "identification after an over, inland ships")
    p.add_argument("--id", default="9000031234", help="ten digits")

    args = ap.parse_args()
    samples, deviation = args.func(args)
    if args.noise > 0:
        rng = np.random.default_rng(1)
        samples = (samples * 0.5) + rng.normal(0, args.noise, len(samples))
        deviation *= 2
    write(args.out, samples, args.rate)
    print(f"wrote {args.out}; only in the 433 MHz ISM band:\n"
          f"  scripts/sdr_test.py fm-tx --freq 433.5 --deviation {deviation} "
          f"{args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
