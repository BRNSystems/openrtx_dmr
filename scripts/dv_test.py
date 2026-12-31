#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""NXDN, D-STAR and P25 test calls: baseband as a WAV file, decoder of captures.

Written from the standards alone, not from the firmware: NXDN TS 1-A and 1-B
version 1.3, JARL D-STAR 7.0, and the published descriptions of P25 named in
docs/specs/p25.md (docs/specs/nxdn.md, docs/specs/dstar.md name the tables).
The two check each other. Examples:

    dv_test.py nxdn-gen call.wav --src 1234 --dst 100 --ran 1
    dv_test.py nxdn-gen call.wav --rate 9600 --cipher 1
    dv_test.py dstar-gen call.wav --my OM1ABC --text "HELLO" --gps
    dv_test.py nxdn-decode call.wav           # also a .npy of sdr_test.py
    dv_test.py dstar-decode rx.npy --voice voice.bin
    dv_test.py p25-gen call.wav --src 1234567 --dst 100 --nac 0x293
    dv_test.py p25-decode rx.npy

sdr_test.py sends the WAV with "fm-tx --deviation 4000": its full scale is
4000 Hz. sdr_test.py "capture" writes the .npy files.
"""

import argparse
import sys
import wave

import numpy as np

WAV_RATE = 48000
FULL_SCALE_HZ = 4000.0


# -- Files ------------------------------------------------------------------

def write_wav(path: str, hz: np.ndarray) -> None:
    pcm = np.clip(hz / FULL_SCALE_HZ, -1, 1) * 32767
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(WAV_RATE)
        w.writeframes(pcm.astype("<i2").tobytes())
    print(f"{path}: {len(hz) / WAV_RATE:.2f} s, send with "
          f"sdr_test.py fm-tx --deviation {FULL_SCALE_HZ:.0f} {path}")


def read_baseband(path: str) -> np.ndarray:
    """Frequency in Hz at 48 kHz, of a WAV of this tool or an IQ capture."""
    if path.endswith(".npy"):
        import sdr_test
        step = sdr_test.RATE // WAV_RATE
        f = sdr_test.discriminator(sdr_test.carrier_on(np.load(path)))
        return sdr_test.lowpass(f, step)[::step]

    with wave.open(path) as w:
        rate = w.getframerate()
        x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
        x = x[::w.getnchannels()] / 32768.0 * FULL_SCALE_HZ
    t = np.arange(int(len(x) * WAV_RATE / rate)) * (rate / WAV_RATE)
    return np.interp(t, np.arange(len(x)), x)


def bits_of(value: int, count: int) -> list:
    return [(value >> (count - 1 - i)) & 1 for i in range(count)]


def number(bits) -> int:
    return int("".join(str(int(b)) for b in bits), 2)


def find_syncs(x: np.ndarray, pattern, sps: int, threshold: float) -> list:
    """(index of the last symbol, sign) where the pattern correlates."""
    p = np.asarray(pattern, dtype=float)
    p = p - p.mean()
    n = len(p)
    last = np.arange((n - 1) * sps, len(x))
    rows = np.stack([x[last - (n - 1 - i) * sps] for i in range(n)])
    rows = rows - rows.mean(axis=0)
    level = np.sqrt((rows ** 2).sum(axis=0) * (p ** 2).sum()) + 1e-9
    rho = (p[:, None] * rows).sum(axis=0) / level
    found = []
    i = 0
    while i < len(rho):
        if abs(rho[i]) < threshold:
            i += 1
            continue
        end = i + 2 * sps
        best = i + int(np.argmax(np.abs(rho[i:end])))
        found.append((int(last[best]), 1 if rho[best] > 0 else -1))
        i = end
    return found


# -- NXDN -------------------------------------------------------------------

NXDN_PREAMBLE = [3, 3, 3, -3, 3, -3, 3, 3, -3, -3, -3, 3]  # table 4.4-1
NXDN_FSW = [-3, 1, -3, 3, -3, -3, 3, 3, -1, 3]             # table 4.4-2
NXDN_LEVEL_HZ = {4800: 350.0, 9600: 800.0}                 # table 3.3-1
DIBIT = {(0, 1): 3, (0, 0): 1, (1, 0): -1, (1, 1): -3}
DIBIT_OF = {v: k for k, v in DIBIT.items()}
VCALL, VCALL_IV, TX_REL, IDLE = 0x01, 0x03, 0x08, 0x10     # table 6.4.5
TONE_1031 = bytes.fromhex("CEA8FE83ACC458200A")            # section 7.2.1.1
NXDN_STEAL = [(0,), (0, 3), (0, 1, 2, 3), (0,)]             # table 5.2-2
CIPHERS = ["none", "scramble", "DES", "AES"]
CALL_TYPES = ["broadcast", "group", "unspecified", "3", "individual", "5",
              "interconnect", "speed dial"]


def nxdn_filter(rate: int, receive: bool) -> np.ndarray:
    """Root raised cosine 0.2, times or over sinc, sections 3.4 and 3.5."""
    sps = WAV_RATE * 2 // rate
    n = 1 << 15
    f = np.abs(np.fft.fftfreq(n)) * sps
    h = np.where(f <= 0.4, 1.0, 0.0)
    edge = (f > 0.4) & (f < 0.6)
    h[edge] = np.cos((2 * np.pi * f[edge] - np.pi * 0.8) / 0.8)
    h = h / np.sinc(f) if receive else h * np.sinc(f)
    h[f >= 0.6] = 0
    t = np.fft.fftshift(np.fft.ifft(h).real)
    half = 8 * sps
    return t[n // 2 - half:n // 2 + half + 1]


def nxdn_scrambler() -> list:
    s = [0, 0, 1, 0, 0, 1, 1, 1, 0]  # S0 first, table 4.6-1
    out = []
    for _ in range(182):
        out.append(-1 if s[0] else 1)
        s = s[1:] + [s[0] ^ s[4]]
    return out


def crc_bits(bits, poly: int, width: int) -> list:
    reg = (1 << width) - 1
    for b in bits:
        top = ((reg >> (width - 1)) & 1) ^ int(b)
        reg = (reg << 1) & ((1 << width) - 1)
        if top:
            reg ^= poly
    return bits_of(reg, width)


def convolve_k5(bits) -> list:
    d = [0, 0, 0, 0]
    out = []
    for b in bits:
        out += [(b + d[2] + d[3]) % 2, (b + d[0] + d[1] + d[3]) % 2]
        d = [b] + d[:3]
    return out


def viterbi(pairs, k: int, outputs) -> list:
    """Hard decisions, None for an erased bit; the tail returns to state 0."""
    states = 1 << (k - 1)
    cost = [0] + [1e9] * (states - 1)
    history = []
    for pair in pairs:
        new = [1e9] * states
        come = [None] * states
        for s in range(states):
            for b in (0, 1):
                want = outputs(b, s)
                c = cost[s] + sum(1 for w, g in zip(want, pair)
                                  if g is not None and g != w)
                to = ((s << 1) | b) & (states - 1)
                if c < new[to]:
                    new[to] = c
                    come[to] = (s, b)
        cost = new
        history.append(come)
    s, bits = 0, []
    for come in reversed(history):
        s, b = come[s]
        bits.append(b)
    return bits[::-1]


def k5_outputs(b: int, s: int):
    d = [(s >> i) & 1 for i in range(4)]
    return (b + d[2] + d[3]) % 2, (b + d[0] + d[1] + d[3]) % 2


class Field:
    """Coding of the SACCH and of the FACCH1, sections 4.5.2.1, 4.5.2.2."""

    def __init__(self, info, width, poly, puncture, rows):
        self.info, self.width, self.poly = info, width, poly
        self.puncture, self.rows = puncture, rows

    def encode(self, bits) -> list:
        coded = convolve_k5(bits + crc_bits(bits, self.poly, self.width)
                            + [0] * 4)
        p = self.puncture
        y = [c for i, c in enumerate(coded) if p[i % len(p)]]
        cols = len(y) // self.rows
        return [y[r * cols + c] for c in range(cols)
                for r in range(self.rows)]

    def decode(self, sent):
        cols = len(sent) // self.rows
        y = [None] * len(sent)
        for i, b in enumerate(sent):
            y[(i % self.rows) * cols + i // self.rows] = int(b)
        p = self.puncture
        it = iter(y)
        total = 2 * (self.info + self.width + 4)
        coded = [next(it) if p[i % len(p)] else None for i in range(total)]
        pairs = list(zip(coded[::2], coded[1::2]))
        bits = viterbi(pairs, 5, k5_outputs)[:self.info + self.width]
        good = crc_bits(bits[:self.info], self.poly, self.width)
        return bits[:self.info] if good == bits[self.info:] else None


SACCH = Field(26, 6, 0x27, [1, 1, 1, 1, 1, 0], 5)
FACCH1 = Field(80, 12, 0x80F, [1, 0, 1, 1], 9)


def nxdn_lich(value: int) -> list:
    bits = bits_of(value, 7)
    bits.append(sum(bits[:4]) % 2)
    return [-3 if b else 3 for b in bits]


def to_symbols(bits) -> list:
    return [DIBIT[(a, b)] for a, b in zip(bits[::2], bits[1::2])]


def nxdn_frame(lich: int, sacch, payload) -> list:
    body = nxdn_lich(lich) + to_symbols(SACCH.encode(sacch) + payload)
    return NXDN_FSW + [s * c for s, c in zip(body, nxdn_scrambler())]


def nxdn_symbols(args) -> list:
    mode = 0 if args.rate == 4800 else 2
    head = bytes([VCALL, 0x80 if args.emergency else 0,
                  ((4 if args.private else 1) << 5) | mode])
    ids = args.src.to_bytes(2, "big") + args.dst.to_bytes(2, "big")
    vcall = head + ids + bytes([(args.cipher << 6) | (1 if args.cipher
                                                      else 0), 0, 0])
    release = bytes([TX_REL]) + head[1:2] + bytes([head[2] & 0xE0]) + ids
    release += bytes(3)
    bits = lambda data: [b for v in data for b in bits_of(v, 8)]
    f_call, f_end = FACCH1.encode(bits(vcall)), FACCH1.encode(bits(release))
    single = bits_of(args.ran, 8) + bits([IDLE, 0, 0])[:18]
    voice = bits(TONE_1031) * 4
    message = bits(vcall)[:72]

    out = [3, 3, -3, -3] * 24 + NXDN_PREAMBLE
    out += nxdn_frame(0b1000000, single, f_call * 2)
    seconds = 0.08 if args.rate == 4800 else 0.04
    for i in range(int(args.seconds / seconds)):
        part = i % 4
        sacch = bits_of(((3 - part) << 6) | args.ran, 8)
        sacch += message[18 * part:18 * part + 18]
        if args.rate == 9600 and part % 2:
            out += nxdn_frame(0b1010000, sacch, f_call * 2)
        else:
            out += nxdn_frame(0b1010110, sacch, voice)
    out += nxdn_frame(0b1000000, single, f_end * 2)
    return out


def shape(symbols, sps: int, taps: np.ndarray) -> np.ndarray:
    up = np.zeros((len(symbols) + 16) * sps)
    up[8 * sps:][:len(symbols) * sps:sps] = symbols
    return np.convolve(up, taps, mode="same")


def cmd_nxdn_gen(args) -> None:
    sps = WAV_RATE * 2 // args.rate
    symbols = nxdn_symbols(args)
    hz = shape(symbols, sps, nxdn_filter(args.rate, False) * sps)
    hz *= NXDN_LEVEL_HZ[args.rate]
    write_wav(args.out, -hz if args.invert else hz)
    if args.symbols:
        print(" ".join(str(s) for s in symbols))


def nxdn_message(bits) -> str:
    data = [number(bits[i:i + 8]) for i in range(0, len(bits) - 7, 8)]
    kind = data[0] & 0x3F
    names = {VCALL: "VCALL", TX_REL: "TX_REL", IDLE: "IDLE",
             VCALL_IV: "VCALL_IV"}
    text = names.get(kind, f"type {kind:02X}")
    if kind in (VCALL, TX_REL):
        text += (f" {data[3] << 8 | data[4]} to {data[5] << 8 | data[6]} "
                 f"{CALL_TYPES[data[2] >> 5]}")
        text += " EMERGENCY" if data[1] & 0x80 else ""
    if kind == VCALL:
        text += f" mode {data[2] & 7} cipher {CIPHERS[data[7] >> 6]}"
    return text


def cmd_nxdn_decode(args) -> None:
    x = read_baseband(args.file)
    good = 0
    voice = b""
    for rate in ([args.rate] if args.rate else [4800, 9600]):
        sps = WAV_RATE * 2 // rate
        y = np.convolve(x, nxdn_filter(rate, True), mode="same")
        parts = {}
        for last, sign in find_syncs(y, NXDN_FSW, sps, 0.9):
            at = last + sps * np.arange(-9, 183)
            if at[-1] >= len(y):
                continue
            s = y[at]
            ref = np.array(NXDN_FSW)
            offset = s[:10].mean()
            level = np.dot(s[:10] - offset, ref) / 74
            s = (s[10:] - offset) / level * nxdn_scrambler()
            lich = [1 if v < 0 else 0 for v in s[:8]]
            hard = np.where(s > 0, np.where(s > 2, 3, 1),
                            np.where(s < -2, -3, -1))
            if sum(lich[:4]) % 2 != lich[7] or not all(
                    abs(v) == 3 for v in hard[:8]):
                continue
            bits = [b for v in hard[8:] for b in DIBIT_OF[int(v)]]
            usc, steal = number(lich[2:4]), number(lich[4:6])
            if steal not in NXDN_STEAL[usc]:
                continue
            sacch = SACCH.decode(bits[:60])
            line = (f"{last / WAV_RATE:7.3f} s {rate} LICH "
                    f"{number(lich[:7]):02X} level {level:5.0f} Hz offset "
                    f"{offset:5.0f} Hz")
            if sacch is None:
                line += " SACCH bad"
            else:
                part = 3 - number(sacch[:2])
                line += f" RAN {number(sacch[2:8])}"
                if usc == 2:
                    parts = {**parts, part: sacch[8:]}
                    if part == 3 and len(parts) == 4:
                        whole = sum((parts[i] for i in range(4)), [])
                        line += " SACCH " + nxdn_message(whole)
                    if part == 3:
                        parts = {}
            for half in (0, 1):
                piece = bits[60 + 144 * half:204 + 144 * half]
                if usc != 1 and not steal & (2 >> half):
                    message = FACCH1.decode(piece)
                    line += (" FACCH1 " + (nxdn_message(message) if message
                                           else "bad"))
                elif usc == 2:
                    voice += number(piece).to_bytes(18, "big")
            good += 1
            print(line)
    print(f"{good} frames, {len(voice) // 9} voice frames")
    if args.voice:
        with open(args.voice, "wb") as f:
            f.write(voice)
        print(f"voice, 9 bytes each, to {args.voice}")


# -- D-STAR -----------------------------------------------------------------

DS_BAUD = 4800
DS_DEVIATION_HZ = 1200.0        # Minimum shift: a quarter of the bit rate
DS_BIT_SYNC = [1, 0] * 32
DS_FRAME_SYNC = [int(c) for c in "111011001010000"]           # 2.1.1 (2)
DS_DATA_SYNC = [int(c) for c in "101010101011010001101000"]   # 4.1.2 d
DS_LAST = [1, 0] * 16 + [int(c) for c in "0001001101011110"]  # 4.1.2 h
DS_SILENCE = bytes.fromhex("9E8D3288261A3F61E8")              # 6.6


def lsb_bits(data) -> list:
    return [(v >> i) & 1 for v in data for i in range(8)]


def lsb_bytes(bits) -> bytes:
    return bytes(sum(int(b) << i for i, b in enumerate(bits[p:p + 8]))
                 for p in range(0, len(bits) - 7, 8))


def ds_scramble(bits) -> list:
    reg = [1] * 7
    out = []
    for b in bits:
        s = reg[3] ^ reg[6]
        reg = [s] + reg[:6]
        out.append(int(b) ^ s)
    return out


def ds_crc(data) -> bytes:
    """CCITT, 0x8408, from ones and inverted, low byte first."""
    crc = 0xFFFF
    for v in data:
        crc ^= v
        for _ in range(8):
            crc = (crc >> 1) ^ (0x8408 if crc & 1 else 0)
    crc ^= 0xFFFF
    return bytes([crc & 0xFF, crc >> 8])


def ds_order() -> list:
    """Coded bit sent at each place: 24 rows, written by columns, AP3."""
    return [r + 24 * c for r in range(24) for c in range(28)
            if r + 24 * c < 660]


def k3_outputs(b: int, s: int):
    d1, d2 = s & 1, s >> 1
    return (b + d1 + d2) % 2, (b + d2) % 2


def ds_header_encode(data: bytes) -> list:
    state = 0
    coded = []
    for b in lsb_bits(data) + [0, 0]:
        coded += k3_outputs(b, state)
        state = ((state << 1) | b) & 3
    return ds_scramble([coded[i] for i in ds_order()])


def ds_header_decode(sent):
    coded = [0] * 660
    for i, b in zip(ds_order(), ds_scramble(sent)):
        coded[i] = b
    bits = viterbi(list(zip(coded[::2], coded[1::2])), 3, k3_outputs)
    data = lsb_bytes(bits[:328])
    return data if ds_crc(data[:39]) == data[39:] else None


def ds_header(args) -> bytes:
    call = lambda s, n: s.upper().ljust(n)[:n].encode("ascii")
    direct = args.rpt1 == "DIRECT"
    data = bytes([0 if direct else 0x40, 0, 0]) + call(args.rpt2, 8)
    data += call(args.rpt1, 8) + call(args.ur, 8) + call(args.my, 8)
    data += call(args.suffix, 4)
    return data + ds_crc(data)


def ds_blocks(args) -> list:
    """Six byte blocks of slow data, chapter 6."""
    blocks = []
    if args.text:
        text = args.text.ljust(20)[:20].encode("ascii")
        blocks += [bytes([0x40 + i]) + text[5 * i:5 * i + 5]
                   for i in range(4)]
    if args.gps:
        body = (f"{args.my.upper()}>API51,DSTAR*:!4808.70N/01706.90E>"
                "OpenRTX test\r").encode("ascii")
        crc = ds_crc(body)
        serial = f"$$CRC{crc[1]:02X}{crc[0]:02X},".encode() + body
        for i in range(0, len(serial), 5):
            piece = serial[i:i + 5]
            blocks.append(bytes([0x30 + len(piece)]) + piece.ljust(5, b"f"))
    return blocks or [b"f" * 6]


def ds_bits(args) -> list:
    out = DS_BIT_SYNC + DS_FRAME_SYNC + ds_header_encode(ds_header(args))
    blocks = ds_blocks(args)
    block = 0
    for i in range(int(args.seconds / 0.42) * 21):
        out += lsb_bits(DS_SILENCE)
        place = i % 21
        if place == 0:
            out += DS_DATA_SYNC
            continue
        data = blocks[block % len(blocks)]
        half = data[:3] if place % 2 else data[3:]
        block += 1 - place % 2
        out += ds_scramble(lsb_bits(half))
    return out + lsb_bits(DS_SILENCE) + DS_LAST


def gmsk(bits, bt: float) -> np.ndarray:
    sps = WAV_RATE // DS_BAUD
    t = np.arange(-2 * sps, 2 * sps + 1) / sps
    g = np.exp(-2 * (np.pi * bt * t) ** 2 / np.log(2))
    nrz = np.repeat(np.array(bits) * 2.0 - 1.0, sps)
    nrz = np.concatenate([np.zeros(4 * sps), nrz, np.zeros(4 * sps)])
    return np.convolve(nrz, g / g.sum(), mode="same") * DS_DEVIATION_HZ


def cmd_dstar_gen(args) -> None:
    bits = ds_bits(args)
    hz = gmsk(bits, args.bt)
    write_wav(args.out, -hz if args.invert else hz)
    if args.symbols:
        print("".join(str(b) for b in bits))


def cmd_dstar_decode(args) -> None:
    sps = WAV_RATE // DS_BAUD
    y = np.convolve(read_baseband(args.file), np.ones(sps - 2) / (sps - 2),
                    mode="same")

    def bits_after(last, sign, count, reference):
        ref = np.array(reference) * 2.0 - 1.0
        s = y[last + sps * np.arange(1 - len(ref), 1)]
        level = np.dot(s - s.mean(), ref - ref.mean())
        level /= ((ref - ref.mean()) ** 2).sum()
        offset = s.mean() - level * ref.mean()
        at = last + sps * np.arange(1, count + 1)
        at = at[at < len(y)]
        return [int((y[i] - offset) / level > 0) for i in at], level, offset

    pattern = DS_BIT_SYNC[-9:] + DS_FRAME_SYNC
    for last, sign in find_syncs(y, np.array(pattern) * 2 - 1, sps, 0.85):
        bits, level, offset = bits_after(last, sign, 660, pattern)
        head = ds_header_decode(bits) if len(bits) == 660 else None
        line = (f"{last / WAV_RATE:7.3f} s header, level {level:.0f} Hz, "
                f"offset {offset:.0f} Hz: ")
        if head is None:
            print(line + "bad CRC")
            continue
        name = lambda a, n: head[a:a + n].decode("ascii", "replace").strip()
        print(line + f"flags {head[:3].hex()} MY {name(27, 8)}/{name(35, 4)}"
              f" UR {name(19, 8)} RPT1 {name(11, 8)} RPT2 {name(3, 8)}")

    text, serial, voice, syncs = {}, b"", b"", 0
    for last, sign in find_syncs(y, np.array(DS_DATA_SYNC) * 2 - 1, sps,
                                 0.85):
        syncs += 1
        bits, _, _ = bits_after(last, sign, 20 * 96, DS_DATA_SYNC)
        block = b""
        for i in range(0, len(bits) - 95, 96):
            voice += lsb_bytes(bits[i:i + 72])
            half = bits[i + 72:i + 96]
            if half == DS_LAST[:24]:
                print(f"{(last + (i + 96) * sps) / WAV_RATE:7.3f} s end")
                break
            block += lsb_bytes(ds_scramble(half))
            if len(block) < 6:
                continue
            if 0x40 <= block[0] <= 0x43:
                text[block[0] & 3] = block[1:]
            elif 0x31 <= block[0] <= 0x35:
                serial += block[1:1 + (block[0] & 7)]
            block = b""
    print(f"{syncs} data syncs, {len(voice) // 9} voice frames")
    if text:
        print("text: " + repr(b"".join(
            text.get(i, b"?????") for i in range(4)).decode("latin-1")))
    if serial:
        print("serial: " + repr(serial.decode("latin-1")))
    if args.voice:
        with open(args.voice, "wb") as f:
            f.write(voice)


# -- P25 phase 1 ------------------------------------------------------------

P25_LEVEL_HZ = 600.0
P25_BCH = 0o6331141367235453    # Generator of the (63,16) code
P25_UNITS = {0: "HDU", 3: "TDU", 5: "LDU1", 7: "TSDU", 10: "LDU2", 12: "PDU",
             15: "TDULC"}


def p25_nid(value: int) -> list:
    rest = value << 47
    for bit in range(62, 46, -1):
        if rest >> bit & 1:
            rest ^= P25_BCH << (bit - 47)
    return bits_of(value << 47 | rest, 63) + [(value ^ value >> 1) & 1]


P25_SYNC = to_symbols(bits_of(0x5575F5FF77FF, 48))


def p25_unit(nac: int, duid: int, body) -> list:
    """Data unit as symbols, a status symbol 00 after each 70 bits."""
    s = P25_SYNC + to_symbols(p25_nid(nac << 4 | duid) + list(body))
    s += [1] * (-len(s) % 35)
    return sum((s[i:i + 35] + [1] for i in range(0, len(s), 35)), [])


def p25_voice_unit(nac: int, duid: int, word, rng) -> list:
    """Voice unit: random bits for the voice, which the firmware does not
    decode, and no parity for the word (see docs/specs/p25.md)."""
    body = list(rng.integers(0, 2, 1680 - 112))
    for i in range(24):
        at = 400 - 112 + 184 * (i // 4) + 10 * (i % 4)
        six = word[6 * i:6 * i + 6]
        body[at:at + 10] = (list(six) + [0] * 6)[:6] + [0] * 4
    return p25_unit(nac, duid, body)


def p25_filter() -> np.ndarray:
    """Raised cosine 1920 to 2880 Hz over the average of a symbol."""
    f = np.arange(0, 2880, 5.0)
    h = np.where(f < 1920, 1, 0.5 + 0.5 * np.cos(2 * np.pi * f / 1920))
    h = h / np.sinc(f / 4800)
    t = np.arange(-60, 61) / WAV_RATE
    taps = np.array([(h * np.cos(2 * np.pi * f * v)).sum() for v in t])
    return taps * np.kaiser(121, 3) * 5.0 * 2 / 4800


def cmd_p25_gen(args) -> None:
    rng = np.random.default_rng(1)
    if args.private:
        word = bytes([3, 0, 0]) + args.dst.to_bytes(3, "big")
    else:
        word = bytes([0, 0, 0x80 if args.emergency else 0, 0])
        word += args.dst.to_bytes(2, "big")
    word += args.src.to_bytes(3, "big")
    crypt = bytes(9) + bytes([args.algorithm]) + args.key.to_bytes(2, "big")
    bits = lambda data: [b for v in data for b in bits_of(v, 8)]

    out = [3, 3, -3, -3] * 24
    out += p25_unit(args.nac, 0, rng.integers(0, 2, 658))
    for _ in range(max(1, round(args.seconds / 0.36))):
        out += p25_voice_unit(args.nac, 5, bits(word), rng)
        out += p25_voice_unit(args.nac, 10, bits(crypt), rng)
    out += p25_unit(args.nac, 3, [0] * 28)
    hz = shape(out, 10, p25_filter()) * P25_LEVEL_HZ
    write_wav(args.out, -hz if args.invert else hz)
    if args.symbols:
        print(" ".join(str(s) for s in out))


def cmd_p25_decode(args) -> None:
    x = read_baseband(args.file)
    y = np.convolve(x, np.ones(10) / 10, mode="same")
    known = {}
    for value in range(1 << 16):
        if value & 15 in P25_UNITS and value >> 4 in (args.nac or range(4096)):
            known[value] = number(p25_nid(value))
    values = np.array(list(known.keys()))
    codes = np.array(list(known.values()), dtype=np.uint64)
    units = 0
    for last, sign in find_syncs(y, P25_SYNC, 10, 0.9):
        at = last + 10 * np.arange(-23, 841)
        at = at[at < len(y)]
        if len(at) < 57:
            continue
        s = y[at]
        level = np.dot(s[:24], P25_SYNC - np.mean(P25_SYNC)) / (
            24 * np.var(P25_SYNC))
        offset = s[:24].mean() - level * np.mean(P25_SYNC)
        s = np.delete((s - offset) / level, np.arange(35, len(s), 36))
        hard = np.where(s > 0, np.where(s > 2, 3, 1), np.where(s < -2, -3, -1))
        bits = [b for v in hard for b in DIBIT_OF[int(v)]]
        nid = np.uint64(number(bits[48:112]))
        errors = np.bitwise_count(codes ^ nid)
        best = int(np.argmin(errors))
        if errors[best] > 11:
            continue
        duid = int(values[best]) & 15
        line = (f"{last / WAV_RATE:7.3f} s level {level:5.0f} Hz offset "
                f"{offset:5.0f} Hz NAC {int(values[best]) >> 4:03X} "
                f"{P25_UNITS[duid]}, {errors[best]} wrong in the NID")
        if duid in (5, 10) and len(bits) >= 1680:
            word = []
            for i in range(24):
                a = 400 + 184 * (i // 4) + 10 * (i % 4)
                word += bits[a:a + 6]
            w = number(word).to_bytes(18, "big")
            if duid == 10:
                line += f" algorithm {w[9]:02X} key {w[10] << 8 | w[11]:04X}"
            else:
                line += (f" format {w[0]:02X} maker {w[1]:02X} "
                         f"{'EMERGENCY ' if w[2] & 0x80 else ''}"
                         f"{int.from_bytes(w[6:9], 'big')} to "
                         f"{int.from_bytes(w[3:6], 'big')}")
        units += 1
        print(line)
    print(f"{units} data units")


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("nxdn-gen", help="NXDN voice call, 1031 Hz tone")
    p.add_argument("out")
    p.add_argument("--rate", type=int, choices=[4800, 9600], default=4800)
    p.add_argument("--src", type=int, default=1234)
    p.add_argument("--dst", type=int, default=100)
    p.add_argument("--private", action="store_true")
    p.add_argument("--ran", type=int, default=1)
    p.add_argument("--emergency", action="store_true")
    p.add_argument("--cipher", type=int, choices=range(4), default=0,
                   help="mark the call as encrypted; the tone stays clear")
    p.add_argument("--seconds", type=float, default=4.0)
    p.add_argument("--invert", action="store_true")
    p.add_argument("--symbols", action="store_true", help="print them")
    p.set_defaults(func=cmd_nxdn_gen)

    p = sub.add_parser("nxdn-decode", help="frames of a WAV or capture")
    p.add_argument("file")
    p.add_argument("--rate", type=int, choices=[4800, 9600], default=0)
    p.add_argument("--voice", default="", help="AMBE+2 frames, 9 bytes each")
    p.set_defaults(func=cmd_nxdn_decode)

    p = sub.add_parser("dstar-gen", help="D-STAR call with silent voice")
    p.add_argument("out")
    p.add_argument("--my", default="OM1ABC")
    p.add_argument("--suffix", default="TEST")
    p.add_argument("--ur", default="CQCQCQ")
    p.add_argument("--rpt1", default="DIRECT")
    p.add_argument("--rpt2", default="DIRECT")
    p.add_argument("--text", default="OPENRTX TEST")
    p.add_argument("--gps", action="store_true", help="D-PRS position")
    p.add_argument("--seconds", type=float, default=4.2)
    p.add_argument("--bt", type=float, default=0.5)
    p.add_argument("--invert", action="store_true")
    p.add_argument("--symbols", action="store_true", help="print the bits")
    p.set_defaults(func=cmd_dstar_gen)

    p = sub.add_parser("dstar-decode", help="calls of a WAV or capture")
    p.add_argument("file")
    p.add_argument("--voice", default="", help="AMBE frames, 9 bytes each")
    p.set_defaults(func=cmd_dstar_decode)

    p = sub.add_parser("p25-gen", help="P25 call, its voice only noise")
    p.add_argument("out")
    p.add_argument("--src", type=int, default=1234567)
    p.add_argument("--dst", type=int, default=100)
    p.add_argument("--private", action="store_true")
    p.add_argument("--nac", type=lambda v: int(v, 0), default=0x293)
    p.add_argument("--emergency", action="store_true")
    p.add_argument("--algorithm", type=lambda v: int(v, 0), default=0x80,
                   help="0x80: not encrypted")
    p.add_argument("--key", type=lambda v: int(v, 0), default=0)
    p.add_argument("--seconds", type=float, default=4.0)
    p.add_argument("--invert", action="store_true")
    p.add_argument("--symbols", action="store_true", help="print them")
    p.set_defaults(func=cmd_p25_gen)

    p = sub.add_parser("p25-decode", help="data units of a WAV or capture")
    p.add_argument("file")
    p.add_argument("--nac", type=lambda v: [int(v, 0)], default=None,
                   help="look for this one only")
    p.set_defaults(func=cmd_p25_decode)

    args = ap.parse_args()
    args.func(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
