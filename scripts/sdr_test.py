#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Over-the-air protocol tests with a UHD SDR (USRP B210) and the radio.

Keep to an ISM band (433.05-434.79 MHz) and low power. Examples:

    sdr_test.py pocsag-tx --freq 433.5 --ric 1234 --text "HELLO"
    sdr_test.py capture --freq 433.5 --seconds 5 rx.npy
    sdr_test.py pocsag-rx rx.npy
    sdr_test.py fsk-check rx.npy     # level and deviation of a capture

Transmit: 2-FSK straight from the IQ, logical 1 below the carrier (the
POCSAG convention). Receive: FM discriminator, then a slicer and a decoder
written for this tool from the POCSAG code definition (ITU-R M.584).
"""

import argparse
import sys

import numpy as np

ISM_LOW = 433.05e6
ISM_HIGH = 434.79e6
RATE = 240000  # SDR sample rate, Hz

SYNC = 0x7CD215D8
IDLE = 0x7A89C197


# -- POCSAG -----------------------------------------------------------------

def bch(info21: int) -> int:
    """Codeword of 21 information bits: BCH(31,21) and even parity."""
    rem = info21 << 10
    for bit in range(30, 9, -1):
        if rem & (1 << bit):
            rem ^= 0x769 << (bit - 10)
    word = (info21 << 11) | ((rem & 0x3FF) << 1)
    return word | (bin(word).count("1") & 1)


def pocsag_words(ric: int, text: str, numeric: bool) -> list:
    """Preamble excluded: the batches of one page, sync words included."""
    if numeric:
        table = "0123456789*U -)("
        digits = [table.index(c) for c in text]
        while len(digits) % 5:
            digits.append(table.index(" "))
        chunks = []
        for i in range(0, len(digits), 5):
            v = 0
            for d in digits[i:i + 5]:
                r = int(f"{d:04b}"[::-1], 2)  # each digit LSB first
                v = (v << 4) | r
            chunks.append(v)
        function = 0
    else:
        bits = []
        for c in text + "\x04":
            v = ord(c)
            bits += [(v >> b) & 1 for b in range(7)]  # LSB first
        while len(bits) % 20:
            bits.append(0)
        chunks = [int("".join(map(str, bits[i:i + 20])), 2)
                  for i in range(0, len(bits), 20)]
        function = 3

    slots = [IDLE] * ((ric & 7) * 2)
    slots.append(bch(((ric >> 3) << 2) | function))
    slots += [bch((1 << 20) | c) for c in chunks]
    while len(slots) % 16:
        slots.append(IDLE)
    slots += [IDLE] * 16  # one idle batch ends it cleanly
    words = []
    for i in range(0, len(slots), 16):
        words.append(SYNC)
        words += slots[i:i + 16]
    return words


def pocsag_bits(ric: int, text: str, numeric: bool) -> np.ndarray:
    bits = [1, 0] * 288
    for w in pocsag_words(ric, text, numeric):
        bits += [(w >> (31 - i)) & 1 for i in range(32)]
    return np.array(bits, dtype=np.int8)


def fsk_iq(bits: np.ndarray, baud: int, deviation: float) -> np.ndarray:
    spb = RATE / baud
    idx = (np.arange(int(len(bits) * spb)) / spb).astype(int)
    freq = np.where(bits[idx] == 1, -deviation, deviation)
    phase = 2 * np.pi * np.cumsum(freq) / RATE
    return (0.7 * np.exp(1j * phase)).astype(np.complex64)


def discriminator(iq: np.ndarray) -> np.ndarray:
    """Instantaneous frequency, Hz."""
    d = np.angle(iq[1:] * np.conj(iq[:-1]))
    return d * RATE / (2 * np.pi)


def lowpass(x: np.ndarray, taps: int) -> np.ndarray:
    return np.convolve(x, np.ones(taps) / taps, mode="same")


def correct(word: int):
    if bch(word >> 11) == word:
        return word
    for b in range(32):
        c = word ^ (1 << b)
        if bch(c >> 11) == c:
            return c
    return None


def decode_bits(bits: list) -> list:
    """Pages found in a bit list: (ric, function, text)."""
    pages = []
    n = len(bits)
    words_at = lambda p: int("".join(map(str, bits[p:p + 32])), 2)
    pos = 0
    while pos + 32 <= n:
        w = words_at(pos)
        inv = False
        if bin(w ^ SYNC).count("1") <= 2:
            pass
        elif bin(w ^ SYNC ^ 0xFFFFFFFF).count("1") <= 2:
            inv = True
        else:
            pos += 1
            continue
        # A run of batches from here
        stream = []
        p = pos
        while p + 32 * 17 <= n:
            s = words_at(p) ^ (0xFFFFFFFF if inv else 0)
            if bin(s ^ SYNC).count("1") > 2:
                break
            for k in range(16):
                cw = words_at(p + 32 + 32 * k) ^ (0xFFFFFFFF if inv else 0)
                stream.append((k // 2, cw))
            p += 32 * 17
        pages += decode_stream(stream)
        pos = max(p, pos + 32)
    return pages


def decode_stream(stream: list) -> list:
    pages = []
    i = 0
    while i < len(stream):
        frame, w = stream[i]
        c = correct(w)
        i += 1
        if c is None or c == IDLE or (c >> 31):
            continue
        ric = (((c >> 13) & 0x3FFFF) << 3) | frame
        function = (c >> 11) & 3
        data = []
        while i < len(stream):
            m = correct(stream[i][1])
            if m is None or not (m >> 31):
                break
            data.append((m >> 11) & 0xFFFFF)
            i += 1
        if function == 0:
            table = "0123456789*U -)("
            text = ""
            for v in data:
                for k in range(5):
                    d = (v >> (16 - 4 * k)) & 0xF
                    text += table[int(f"{d:04b}"[::-1], 2)]
            text = text.rstrip()
        else:
            bits = "".join(f"{v:020b}" for v in data)
            text = ""
            for k in range(0, len(bits) - 6, 7):
                ch = int(bits[k:k + 7][::-1], 2)
                if ch in (0, 4):
                    break
                text += chr(ch)
        pages.append((ric, function, text))
    return pages


def slice_bits(freq: np.ndarray, baud: int) -> list:
    """Bits of a discriminator signal: clock from the edges."""
    spb = RATE / baud
    x = lowpass(freq, max(1, int(spb / 2)))
    x = x - np.median(x)
    level = (x < 0).astype(np.int8)  # 1 below the carrier
    edges = np.nonzero(np.diff(level))[0]
    bits = []
    if len(edges) == 0:
        return bits
    t = edges[0] + spb / 2
    e = 0
    while t < len(level):
        # Pull the clock towards the nearest edge
        while e < len(edges) and edges[e] < t - spb / 2:
            e += 1
        if e < len(edges) and abs(edges[e] - (t - spb / 2)) < spb / 2:
            t += (edges[e] + spb / 2 - t) * 0.3
        bits.append(int(level[int(t)]))
        t += spb
    return bits


# -- SDR --------------------------------------------------------------------

def check_freq(freq: float) -> None:
    if not ISM_LOW <= freq <= ISM_HIGH:
        sys.exit(f"Error: {freq / 1e6:.4f} MHz is outside the 433 MHz ISM band")


def usrp(args):
    import uhd
    return uhd.usrp.MultiUSRP(args.device)


LO_OFFSET = 150e3  # LO away from the signal: its leakage is out of band


def transmit(args, iq: np.ndarray, repeat: int = 1) -> None:
    """Send iq repeat times, 0.2 s apart, from one opening of the SDR."""
    import uhd
    dev = usrp(args)
    dev.set_tx_rate(RATE)
    dev.set_tx_freq(uhd.types.TuneRequest(args.freq, LO_OFFSET))
    dev.set_tx_gain(args.gain)
    dev.set_tx_antenna("TX/RX")
    streamer = dev.get_tx_stream(uhd.usrp.StreamArgs("fc32", "sc16"))
    gap = np.zeros(RATE // 5, dtype=np.complex64)
    burst = np.concatenate([gap, iq] * repeat + [gap])
    md = uhd.types.TXMetadata()
    chunk = streamer.get_max_num_samps() * 8
    for i in range(0, len(burst), chunk):
        part = np.ascontiguousarray(burst[i:i + chunk].reshape(1, -1))
        md.end_of_burst = i + chunk >= len(burst)
        streamer.send(part, md)
    # Let the last samples leave before the device closes
    import time
    time.sleep(0.3)


def capture(args) -> np.ndarray:
    import uhd
    dev = usrp(args)
    dev.set_rx_rate(RATE)
    dev.set_rx_freq(uhd.types.TuneRequest(args.freq, LO_OFFSET))
    dev.set_rx_gain(args.rx_gain)
    n = int(args.seconds * RATE)
    streamer = dev.get_rx_stream(uhd.usrp.StreamArgs("fc32", "sc16"))
    buf = np.zeros((1, streamer.get_max_num_samps()), dtype=np.complex64)
    out = np.zeros(n, dtype=np.complex64)
    md = uhd.types.RXMetadata()
    cmd = uhd.types.StreamCMD(uhd.types.StreamMode.start_cont)
    cmd.stream_now = True
    streamer.issue_stream_cmd(cmd)
    got = 0
    while got < n:
        k = streamer.recv(buf, md)
        k = min(k, n - got)
        out[got:got + k] = buf[0, :k]
        got += k
    streamer.issue_stream_cmd(
        uhd.types.StreamCMD(uhd.types.StreamMode.stop_cont))
    return out


# -- Commands ---------------------------------------------------------------

def cmd_pocsag_tx(args) -> None:
    bits = pocsag_bits(args.ric, args.text, args.numeric)
    iq = fsk_iq(bits, args.baud, args.deviation)
    transmit(args, iq, args.repeat)
    print(f"sent RIC {args.ric} '{args.text}' at {args.freq / 1e6:.4f} MHz,"
          f" {args.baud} baud, gain {args.gain} dB")


def cmd_fm_tone(args) -> None:
    t = np.arange(int(args.seconds * RATE)) / RATE
    phase = 2 * np.pi * np.cumsum(args.deviation *
                                  np.sin(2 * np.pi * args.tone * t)) / RATE
    transmit(args, (0.7 * np.exp(1j * phase)).astype(np.complex64))
    print(f"sent {args.tone:.0f} Hz at {args.deviation:.0f} Hz deviation, "
          f"{args.seconds} s, gain {args.gain} dB")


def cmd_sinad(args) -> None:
    """SINAD of a 16-bit mono recording of the radio's audio."""
    x = np.fromfile(args.file, dtype="<i2").astype(float)
    x = x[int(args.rate * 0.5):]
    x -= x.mean()
    spec = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / args.rate)
    band = (f > 300) & (f < 3000)
    tone = band & (np.abs(f - args.tone) < 30)
    total = spec[band].sum()
    noise = spec[band & ~tone].sum()
    print(f"SINAD {10 * np.log10(total / max(noise, 1e-12)):.1f} dB, "
          f"level {10 * np.log10(np.mean(x ** 2) + 1e-12):.1f} dB")


def cmd_capture(args) -> None:
    iq = capture(args)
    np.save(args.out, iq)
    p = 10 * np.log10(np.mean(np.abs(iq) ** 2) + 1e-20)
    print(f"{len(iq)} samples to {args.out}, mean power {p:.1f} dBFS")


def bursts(iq: np.ndarray) -> list:
    """Carrier-on stretches of a capture: a squelch at 10 dB under the peak,
    held 20 ms over short dips."""
    mag = lowpass(np.abs(iq), RATE // 1000)
    on = mag > 0.3 * mag.max()
    out = []
    start = None
    off = 0
    for i in np.nonzero(np.diff(on.astype(np.int8)))[0]:
        if on[i + 1] and start is None:
            start = i
        elif not on[i + 1] and start is not None:
            off = i
            out.append((start, off))
            start = None
    if start is not None:
        out.append((start, len(iq)))
    merged = []
    for a, b in out:
        if merged and a - merged[-1][1] < RATE // 50:
            merged[-1] = (merged[-1][0], b)
        else:
            merged.append((a, b))
    return [iq[a:b] for a, b in merged if b - a > RATE // 10]


def cmd_pocsag_rx(args) -> None:
    iq = np.load(args.file)
    found = []
    for burst in bursts(iq):
        f = discriminator(burst)
        for baud in (args.baud,) if args.baud else (512, 1200, 2400):
            for ric, fn, text in decode_bits(slice_bits(f, baud)):
                found.append((baud, ric, fn, text))
    for baud, ric, fn, text in found:
        print(f"{baud} baud RIC {ric} function {fn}: {text}")
    if not found:
        print("no page decoded")
        sys.exit(1)


def carrier_offset(iq: np.ndarray) -> float:
    """Frequency of the strongest tone, Hz from the tuned frequency."""
    n = 1 << 18
    mag = np.abs(iq)
    seg = iq[mag > 0.3 * mag.max()][:n]
    spec = np.abs(np.fft.fftshift(np.fft.fft(seg * np.hanning(len(seg)))))
    freqs = np.fft.fftshift(np.fft.fftfreq(len(seg), 1 / RATE))
    k = int(np.argmax(spec))
    # Parabolic interpolation of the peak
    if 0 < k < len(spec) - 1:
        a, b, c = np.log(spec[k - 1:k + 2] + 1e-12)
        k = k + 0.5 * (a - c) / (a - 2 * b + c)
    return float(np.interp(k, np.arange(len(freqs)), freqs))


def cmd_carrier(args) -> None:
    iq = np.load(args.file) if args.file else capture(args)
    off = carrier_offset(iq)
    p = 10 * np.log10(np.mean(np.abs(iq) ** 2) + 1e-20)
    print(f"carrier {off:+.0f} Hz from the tuned frequency "
          f"({off / (args.freq or 433.5e6) * 1e6:+.2f} ppm), {p:.1f} dBFS")
    print(f"use --offset {off:.0f}")


def cmd_fsk_check(args) -> None:
    iq = np.load(args.file)
    mag = np.abs(iq)
    on = mag > 0.3 * mag.max()
    p = 10 * np.log10(np.mean(mag[on] ** 2) + 1e-20)
    f = lowpass(discriminator(iq)[on[1:]], 20)
    print(f"carrier {p:.1f} dBFS over {on.mean() * 100:.0f}% of the capture,"
          f" deviation {np.percentile(f, 5):+.0f} .. "
          f"{np.percentile(f, 95):+.0f} Hz")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--device", default="type=b200")
    sub = ap.add_subparsers(dest="cmd", required=True)

    def radio(p):
        p.add_argument("--freq", type=float, default=433.5,
                       help="MHz, in the ISM band")
        p.add_argument("--offset", type=float, default=0.0,
                       help="Hz added to the SDR tuning, from 'carrier', so "
                            "that it matches the radio's oscillator")

    p = sub.add_parser("pocsag-tx", help="send a page")
    radio(p)
    p.add_argument("--ric", type=int, default=1234)
    p.add_argument("--text", default="OPENRTX TEST")
    p.add_argument("--numeric", action="store_true")
    p.add_argument("--baud", type=int, default=1200)
    p.add_argument("--deviation", type=float, default=4500.0)
    p.add_argument("--gain", type=float, default=40.0, help="TX gain, dB")
    p.add_argument("--repeat", type=int, default=1)
    p.set_defaults(func=cmd_pocsag_tx)

    p = sub.add_parser("fm-tone", help="send an FM test tone")
    radio(p)
    p.add_argument("--tone", type=float, default=1000.0)
    p.add_argument("--deviation", type=float, default=3000.0)
    p.add_argument("--seconds", type=float, default=4.0)
    p.add_argument("--gain", type=float, default=40.0)
    p.set_defaults(func=cmd_fm_tone)

    p = sub.add_parser("sinad", help="SINAD of a recording (raw s16le)")
    p.add_argument("--rate", type=int, default=8000)
    p.add_argument("--tone", type=float, default=1000.0)
    p.add_argument("file")
    p.set_defaults(func=cmd_sinad)

    p = sub.add_parser("capture", help="record IQ to a .npy file")
    radio(p)
    p.add_argument("--seconds", type=float, default=5.0)
    p.add_argument("--rx-gain", type=float, default=40.0)
    p.add_argument("out")
    p.set_defaults(func=cmd_capture)

    p = sub.add_parser("pocsag-rx", help="decode pages in a capture")
    p.add_argument("--baud", type=int, default=0)
    p.add_argument("file")
    p.set_defaults(func=cmd_pocsag_rx)

    p = sub.add_parser("carrier", help="measure the radio's carrier offset "
                                       "(key it unmodulated meanwhile)")
    radio(p)
    p.add_argument("--seconds", type=float, default=1.0)
    p.add_argument("--rx-gain", type=float, default=40.0)
    p.add_argument("--file", default="")
    p.set_defaults(func=cmd_carrier)

    p = sub.add_parser("fsk-check", help="level and deviation of a capture")
    p.add_argument("file")
    p.set_defaults(func=cmd_fsk_check)

    args = ap.parse_args()
    if hasattr(args, "freq"):
        args.freq *= 1e6
        check_freq(args.freq)
        args.freq += args.offset
    args.func(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
