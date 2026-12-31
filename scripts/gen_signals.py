#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write test signals for the receive-only decoders as WAV files.

    gen_signals.py dsc --out dsc.wav                 # distress alert
    gen_signals.py dsc --kind test --out dsc.wav     # test call
    gen_signals.py atis --out atis.wav               # ship identification
    gen_signals.py flex --out flex.wav               # pager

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
    # A distress alert is sent five times without a pause (11.1); the
    # modulation index is 2 (1.3.2)
    return np.tile(call, 5 if args.kind == "distress" else 1), 4200


def cmd_atis(args) -> tuple:
    if not args.id.startswith("9000"):
        raise SystemExit("Error: a test identity is 9000 and 6 digits")
    speech = 0.5 * np.sin(2 * np.pi * 700 * np.arange(RATE) / RATE)
    code = dsc_audio(dsc_sequence(121, dsc_id(args.id), 127))
    # At the end of the over (B.1.1), modulation index 1 (B.1.3)
    return np.concatenate([speech, code]), 2100


# -- 406 MHz distress beacons, first generation (C/S T.001, issue 4, rev. 7)

BEACON_BAUD = 400
BEACON_PHASE = 1.1  # Radians, a 1 starts with the positive one (2.3.6)
BEACON_EDGE = 150e-6  # Seconds, 10 to 90 % (2.3.6)
BEACON_CARRIER = 0.16  # Seconds without modulation (2.2.4)


def number_bits(value: int, count: int) -> str:
    return format(value, f"0{count}b")


def bch(data: str, generator: str) -> str:
    """Remainder of the data, moved up, by the generator (B1, B2)."""
    count = len(generator) - 1
    rest = [int(c) for c in data] + [0] * count
    for i in range(len(data)):
        if rest[i]:
            for j, c in enumerate(generator):
                rest[i + j] ^= int(c)
    return "".join(map(str, rest[-count:]))


def beacon_fine(value: float) -> tuple:
    """A coordinate as quarters of a degree and the rest in 4 s (A3.3.5)."""
    total = round(abs(value) * 900)
    coarse = round(total / 225)
    rest = total - coarse * 225
    fine = ("1" if rest >= 0 else "0") + number_bits(abs(rest) // 15, 5)
    return coarse, fine + number_bits(abs(rest) % 15, 4)


def beacon_message(kind: str, number: int, lat: float, lon: float) -> str:
    """Bits 25 to 112 or 144. Only the protocols that are for tests, with a
    country code that is not given out: 0."""
    country = number_bits(0, 10)
    if kind == "user":
        # Test user protocol, short message (table A2)
        first = "01" + country + "111" + number_bits(number, 46)
        second = "000000"
    else:
        # Standard location protocol, for tests: 1110 (A3.3.5.5)
        la, fine_la = beacon_fine(lat)
        lo, fine_lo = beacon_fine(lon)
        first = "10" + country + "1110" + number_bits(number, 24)
        first += ("1" if lat < 0 else "0") + number_bits(la, 9)
        first += ("1" if lon < 0 else "0") + number_bits(lo, 10)
        second = "1101" + "10" + fine_la + fine_lo
        second += bch(second, "1010100111001")
    return first + bch(first, "1001101101100111100011") + second


def cmd_beacon(args) -> tuple:
    message = beacon_message(args.kind, args.number, args.lat, args.lon)
    sync = "011010000" if args.self_test else "000101111"  # 2.2.4
    bits = np.array([int(c) for c in "1" * 15 + sync + message])
    n = np.arange(int(len(bits) * RATE / BEACON_BAUD))
    place = n * BEACON_BAUD / RATE
    level = 2 * bits[place.astype(int)] - 1
    level = np.where(place % 1 < 0.5, level, -level).astype(float)
    level = np.concatenate([np.zeros(int(BEACON_CARRIER * RATE)), level,
                            np.zeros(RATE // 50)])
    edge = max(1, round(BEACON_EDGE / 0.8 * RATE))
    phase = BEACON_PHASE * np.convolve(level, np.ones(edge) / edge, "same")
    # Sent as FM: the frequency is what the phase changes by
    deviation = 2500
    return np.diff(phase) * RATE / (2 * np.pi * deviation), deviation


# -- DFM radiosondes (docs/specs/radiosonde.md names the two descriptions)

DFM_BAUD = 2500  # Symbols; two of opposite level are a bit
DFM_HEADER = "0100010111001111"
DFM_FRAME = 280 / 1250  # Seconds


def dfm_block(nibbles: str) -> str:
    """Hamming (8, 4) words of the nibbles, sent across them."""
    words = []
    for digit in nibbles:
        d = [int(c) for c in number_bits(int(digit, 16), 4)]
        parity = [d[1] ^ d[2] ^ d[3], d[0] ^ d[2] ^ d[3],
                  d[0] ^ d[1] ^ d[3], d[0] ^ d[1] ^ d[2]]
        words.append(d + parity)
    return "".join(str(word[row]) for row in range(8) for word in words)


def dfm_fix(second: int, args) -> list:
    """The five data blocks of a second, 12 nibbles and what they are."""
    height = args.height + args.climb * second
    return [
        f"{0:06X}{second & 0xFF:02X}{0:04X}0",
        f"{0:08X}{second % 60 * 1000:04X}1",
        f"{round(args.lat * 1e7) & 0xFFFFFFFF:08X}{1234:04X}2",
        f"{round(args.lon * 1e7) & 0xFFFFFFFF:08X}{9000:04X}3",
        f"{round(height * 100) & 0xFFFFFFFF:08X}"
        f"{round(args.climb * 100) & 0xFFFF:04X}4",
    ]


def dfm_sensors(args) -> list:
    """Sensor blocks in turns; the highest channel has the serial number."""
    number = args.serial
    if args.type == "06":
        last = [f"6{number % 1000000:06d}"] * 2
        channels = [f"{c}5A1230" for c in range(4, 6)]
    else:
        last = [f"AC{number >> 16:04X}0", f"AC{number & 0xFFFF:04X}1"]
        channels = [f"{c:X}5A1235" for c in range(8, 10)]
    turns = []
    for other in channels + last[:1] + channels + last[1:]:
        turns += ["05A1230", "15A1230", other]
    return turns


def cmd_dfm(args) -> tuple:
    count = round(args.seconds / DFM_FRAME)
    sensors = dfm_sensors(args)
    blocks = []
    for second in range(count):
        blocks += dfm_fix(second, args)
    bits = ""
    for i in range(count):
        bits += DFM_HEADER + dfm_block(sensors[i % len(sensors)])
        bits += dfm_block(blocks[2 * i]) + dfm_block(blocks[2 * i + 1])
    # A 1 is high, then low; the DFM-09 is the other way round
    symbols = "".join("10" if b == "1" else "01" for b in bits)
    level = np.array([1.0 if s == "1" else -1.0 for s in symbols])
    if args.type != "06":
        level = -level
    n = np.arange(int(len(level) * RATE / DFM_BAUD))
    signal = level[n * DFM_BAUD // RATE]
    width = round(0.4 * RATE / DFM_BAUD)  # Rounded edges
    return np.convolve(signal, np.ones(width) / width, "same"), 4000


# -- FLEX pagers (docs/specs/flex.md names the pages of the MC68175 data sheet)

# Code in the synchronisation, symbols a second, levels
FLEX_MODES = {"1600": (0x870C, 1600, 2), "3200": (0x7B18, 3200, 2),
              "3200-4": (0xB068, 1600, 4), "6400": (0xDEA0, 3200, 4)}
FLEX_DIGITS = "0123456789?U -]["


def flex_word(info: int) -> str:
    """The 32 bits of a word as they are sent, the lowest first."""
    first = number_bits(info & 0x1FFFFF, 21)[::-1]
    word = first + bch(first, "11101101001")
    return word + str(word.count("1") % 2)


def flex_summed(info: int) -> int:
    """With the check of the first four bits: all groups add up to 15."""
    total = sum((info >> i) & 15 for i in range(4, 21, 4))
    return info | (15 - total) & 15


def flex_check(words: list, width: int) -> int:
    """Check character of a message (tables A-3 and A-9)."""
    total = sum((w & 255) + (w >> 8 & 255) + (w >> 16) for w in words)
    if width == 6:
        total = (total & 63) + (total >> 6 & 3)
    return ~total & ((1 << width) - 1)


def flex_packed(values: list, bits: int, head: str, fill: int) -> list:
    """Characters, low bit first, after some bits, in words of 21."""
    text = head + "".join(number_bits(v, bits)[::-1] for v in values)
    while len(text) % 21 and 21 - len(text) % 21 >= bits:
        text += number_bits(fill, bits)[::-1]
    text = text.ljust(-(-len(text) // 21) * 21, "0")
    return [int(text[i:i + 21][::-1], 2) for i in range(0, len(text), 21)]


def flex_address(capcode: int) -> list:
    """One or two words (page A-30)."""
    if capcode <= 1933312:
        return [capcode + 32768]
    if capcode < 2101249:
        raise SystemExit("Error: no such capcode")
    first, second = capcode - 2068481, (capcode - 2068481) // 32768
    if capcode <= 1075843072:
        return [first % 32768 + 1, 2097151 - second]
    if capcode <= 3223326720:
        return [first % 32768 + 1, 1933312 + second]
    first = capcode - 2068479
    return [first % 32768 + 2064383, 1867776 + first // 32768]


def flex_message(kind: str, text: str) -> tuple:
    """Type of the vector, its bits 14 to 20 and the words."""
    if kind == "tone":
        return 2, 1 << 1, []
    if kind == "numeric":
        words = flex_packed([FLEX_DIGITS.index(c) for c in text], 4, "00", 12)
        check = flex_check(words, 6)
        words[0] |= check >> 4
        return 3, (len(words) - 1) | (check & 15) << 3, words
    values = [ord(c) for c in text]
    words = flex_packed([~sum(values) & 127] + values, 7, "", 3)
    words.insert(0, 3 << 11)
    words[0] |= flex_check(words, 10)
    return 5, len(words), words


def flex_phase(pages: list) -> list:
    """The 88 words of a phase with these pages (page A-6)."""
    addresses, vectors, messages = [], [], []
    count = sum(len(flex_address(capcode)) for capcode, _, _ in pages)
    place = 1 + 2 * count
    for capcode, kind, text in pages:
        address = flex_address(capcode)
        type_, size, words = flex_message(kind, text)
        extra = []
        if len(address) == 2:
            # The first word of the message is beside the vector
            extra = [words.pop(0) if words else 0]
        at = place + len(messages)
        if kind == "tone":
            vectors.append(flex_summed(type_ << 4 | 1 << 7))
        else:
            vectors.append(flex_summed(type_ << 4 | at << 7 | size << 14))
        vectors += extra
        addresses += address
        messages += words
    info = flex_summed((1 + count) << 10)
    words = [info] + addresses + vectors + messages
    if len(words) > 88:
        raise SystemExit("Error: too long for a frame")
    return words + [0x1FFFFF if i % 2 else 0 for i in range(len(words), 88)]


def flex_frame(mode: str, phases: list, number: int) -> np.ndarray:
    """Levels at 3200 a second, -3 to 3."""
    code, rate, levels = FLEX_MODES[mode]
    marker = 0xA6C6AAAA
    # 16 bits more than the 32 of the start, a 1 is the lower frequency
    sync = "10" * 16 + number_bits(code, 16) + number_bits(marker, 32)
    sync += number_bits(code ^ 0xFFFF, 16) + "10" * 8
    head = [-3 if c == "1" else 3 for c in sync]
    info = flex_word(flex_summed(3 << 4 | (number % 128) << 8))
    head += [3 if c == "1" else -3 for c in info]
    out = [np.repeat(head, 2)]
    out.append(np.repeat([3, -3] * (rate // 80), 3200 // rate))

    sent = [[flex_word(w) for w in phase] for phase in phases]
    columns = [[p[block * 8 + i][bit] == "1" for block in range(11)
                for bit in range(32) for i in range(8)] for p in sent]
    data = []
    for i in range(2816):
        for pair in range(rate // 1600):
            high = columns[pair * 2][i]
            inner = levels == 4 and columns[pair * 2 + 1][i]
            data.append((3 if high else -3) // (3 if inner else 1))
    out.append(np.repeat(data, 3200 // rate))
    return np.concatenate(out)


def cmd_flex(args) -> tuple:
    page = [(args.capcode, args.kind, args.text)]
    phases = [flex_phase([]) for _ in range(4)]
    _, rate, levels = FLEX_MODES[args.mode]
    # Phases of the mode, by the bit of a symbol and the symbol of a pair
    used = [i for i in range(4)
            if (i < 2 or rate == 3200) and (i % 2 == 0 or levels == 4)]
    phases[used[args.phase % len(used)]] = flex_phase(page)
    level = np.concatenate([flex_frame(args.mode, phases, i)
                            for i in range(args.frames)]) / 3
    n = np.arange(int(len(level) * RATE / 3200))
    signal = level[n * 3200 // RATE]
    # Rounded edges, an eighth of a millisecond
    width = RATE // 8000
    return np.convolve(signal, np.ones(width) / width, "same"), 4800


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

    p = signal("beacon", cmd_beacon, "406 MHz distress beacon, test protocols")
    p.add_argument("--kind", choices=("location", "user"), default="location",
                   help="long message with a position, or a short one")
    p.add_argument("--self-test", action="store_true",
                   help="with the frame synchronisation of a self-test")
    p.add_argument("--number", type=int, default=1234)
    p.add_argument("--lat", type=float, default=50.0833)
    p.add_argument("--lon", type=float, default=14.4167)

    p = signal("dfm", cmd_dfm, "weather balloon, Graw DFM")
    p.add_argument("--type", choices=("06", "09"), default="09")
    p.add_argument("--serial", type=int, default=123456)
    p.add_argument("--seconds", type=float, default=20)
    p.add_argument("--lat", type=float, default=50.0833)
    p.add_argument("--lon", type=float, default=14.4167)
    p.add_argument("--height", type=float, default=1000)
    p.add_argument("--climb", type=float, default=5.0, help="m/s")

    p = signal("flex", cmd_flex, "FLEX pager")
    p.add_argument("--mode", choices=FLEX_MODES, default="1600",
                   help="bits a second; 3200-4 is 3200 with four levels")
    p.add_argument("--kind", choices=("alpha", "numeric", "tone"),
                   default="alpha")
    p.add_argument("--capcode", type=int, default=1234567)
    p.add_argument("--text", default="FLEX test")
    p.add_argument("--phase", type=int, default=0,
                   help="which of the streams of the mode has the page")
    p.add_argument("--frames", type=int, default=1, help="1.875 s each")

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
