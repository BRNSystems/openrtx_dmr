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
    sdr_test.py keying rx.npy        # CW/OOK: drift of each key-down
    sdr_test.py sstv-rx rx.npy --out pic.png --ref sent.png
    sdr_test.py sstv-tx --freq 433.5 picture.png
    m17_signal_tool -s "TEXT" sms.raw; sdr_test.py m17-tx sms.raw
    sdr_test.py m17-rx rx.npy audio.raw; m17_replay_tool -r 24000 audio.raw
    sdr_test.py fm-tx --freq 433.5 audio.wav     # e.g. gen_packets AFSK
    sdr_test.py fm-rx rx.npy audio.wav --rate 22050   # for multimon-ng

Transmit: 2-FSK straight from the IQ, logical 1 below the carrier (the
POCSAG convention). Receive: FM discriminator, then a slicer and a decoder
written for this tool from the POCSAG code definition (ITU-R M.584).
"""

import argparse
import sys

import numpy as np

# Free of licence in the EU, at low power: the 433 MHz ISM band, and for tests of
# the VHF side the short range devices at 169.4 MHz (1 % of the time)
TX_BANDS = ((433.05e6, 434.79e6), (169.4e6, 169.475e6))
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
    if not any(low <= freq <= high for low, high in TX_BANDS):
        sys.exit(f"Error: {freq / 1e6:.4f} MHz is outside the free bands at "
                 "433 and 169.4 MHz")


def usrp(args):
    """Open the SDR on the RF port the antenna for 433 MHz is on."""
    import uhd
    dev = uhd.usrp.MultiUSRP(args.device)
    spec = uhd.usrp.SubdevSpec(SUBDEVS[args.port])
    dev.set_rx_subdev_spec(spec)
    dev.set_tx_subdev_spec(spec)
    return dev


LO_OFFSET = 150e3  # LO away from the signal: its leakage is out of band
ANTENNA = "TX/RX"  # Connector of the port the antenna is on, for TX and RX
# RF A and RF B of a B210 (UHD manual, USRP B2x0, "Subdevice Specifications")
SUBDEVS = {"A": "A:A", "B": "A:B"}


def transmit(args, iq: np.ndarray, repeat: int = 1) -> None:
    """Send iq repeat times, 0.2 s apart, from one opening of the SDR."""
    import uhd
    dev = usrp(args)
    dev.set_tx_rate(RATE)
    dev.set_tx_freq(uhd.types.TuneRequest(args.freq, LO_OFFSET))
    dev.set_tx_gain(args.gain)
    dev.set_tx_antenna(ANTENNA)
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
    # The antenna is on the port's TX/RX connector, as for transmit
    dev.set_rx_antenna(ANTENNA)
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


# -- SSTV, Martin M1 ---------------------------------------------------------
#
# Timing from the published mode definition: VIS header 1900 Hz 300 ms,
# 1200 Hz 10 ms, 1900 Hz 300 ms, then 30 ms bits: start (1200 Hz), seven data
# bits LSB first (1100 Hz one, 1300 Hz zero), even parity, stop (1200 Hz).
# Each of the 256 lines: sync 1200 Hz, porch 1500 Hz, then green, blue and
# red scans of 320 pixels, each followed by a 1500 Hz separator. Black is
# 1500 Hz, white 2300 Hz.

AUDIO = 48000  # Audio rate inside this tool, Hz
M1_VIS = 44
M1_SYNC = 4.862e-3
M1_PORCH = 0.572e-3
M1_SCAN = 146.432e-3
M1_LINE = M1_SYNC + M1_PORCH + 3 * (M1_SCAN + M1_PORCH)
M1_WIDTH = 320
M1_HEIGHT = 256
VIS_BIT = 30e-3


def m1_tones(rgb: np.ndarray) -> list:
    """(frequency, seconds) of a 256 x 320 x 3 picture, VIS included."""
    out = [(1900, 0.3), (1200, 0.01), (1900, 0.3), (1200, VIS_BIT)]
    bits = [(M1_VIS >> i) & 1 for i in range(7)]
    bits.append(sum(bits) & 1)
    out += [(1100 if b else 1300, VIS_BIT) for b in bits]
    out.append((1200, VIS_BIT))
    px = M1_SCAN / M1_WIDTH
    for row in rgb:
        out += [(1200, M1_SYNC), (1500, M1_PORCH)]
        for channel in (1, 2, 0):
            out += [(1500 + 800 * v / 255, px) for v in row[:, channel]]
            out.append((1500, M1_PORCH))
    return out


def tone_audio(tones: list) -> np.ndarray:
    """Phase-continuous audio of a tone list, at AUDIO, exact in time."""
    edges = np.cumsum([0.0] + [d for _, d in tones])
    n = int(edges[-1] * AUDIO)
    t = np.arange(n) / AUDIO
    idx = np.searchsorted(edges, t, side="right") - 1
    freq = np.array([f for f, _ in tones])[np.minimum(idx, len(tones) - 1)]
    return np.sin(2 * np.pi * np.cumsum(freq) / AUDIO)


def fm_audio(iq: np.ndarray) -> np.ndarray:
    """Demodulated audio of a capture, at AUDIO, its carrier offset removed."""
    f = discriminator(iq)
    f = lowpass(f, RATE // 8000)[::RATE // AUDIO]
    return f - lowpass(f, AUDIO // 50)


def tone_track(audio: np.ndarray) -> np.ndarray:
    """Instantaneous frequency of the audio tone, Hz, at AUDIO."""
    spec = np.fft.fft(audio)
    h = np.zeros(len(audio))
    h[0] = 1
    h[1:(len(audio) + 1) // 2] = 2
    if len(audio) % 2 == 0:
        h[len(audio) // 2] = 1
    analytic = np.fft.ifft(spec * h)
    d = np.angle(analytic[1:] * np.conj(analytic[:-1])) * AUDIO / (2 * np.pi)
    return lowpass(np.concatenate([d, d[-1:]]), 8)


def find_vis(track: np.ndarray) -> int:
    """Sample where the VIS start bit begins, or -1."""
    bit = int(VIS_BIT * AUDIO)
    lead = int(0.25 * AUDIO)
    m_bit = lowpass(track, bit)
    m_lead = lowpass(track, lead)
    for s in range(lead + bit, len(track) - 10 * bit, AUDIO // 1000):
        if (abs(m_bit[s + bit // 2] - 1200) < 60
                and abs(m_lead[s - lead // 2 - AUDIO // 200] - 1900) < 60):
            # Slide to the 1900/1200 edge
            while s > 0 and track[s - 1] < 1550:
                s -= 1
            return s
    return -1


def m1_decode(track: np.ndarray):
    """(VIS code, 256 x 320 x 3 picture) of a tone track, or None."""
    s = find_vis(track)
    if s < 0:
        return None
    bit = VIS_BIT * AUDIO
    code = 0
    for i in range(7):
        c = int(s + (i + 1.5) * bit)
        f = np.mean(track[c - int(bit / 4):c + int(bit / 4)])
        code |= (1 if f < 1200 else 0) << i
    start = s + 10 * bit
    img = np.zeros((M1_HEIGHT, M1_WIDTH, 3), dtype=np.uint8)
    sync = int(M1_SYNC * AUDIO)
    px = M1_SCAN / M1_WIDTH * AUDIO
    for y in range(M1_HEIGHT):
        line = start + y * M1_LINE * AUDIO
        # Follow the sync pulse: the two clocks differ by some ppm
        lo, hi = int(line) - 48, int(line) + 48
        if lo >= 0 and hi + sync < len(track):
            cost = [np.mean(np.abs(track[k:k + sync] - 1200))
                    for k in range(lo, hi)]
            best = lo + int(np.argmin(cost))
            if min(cost) < 150:
                start += (best - line) / 4
                line = start + y * M1_LINE * AUDIO
        scan = line + (M1_SYNC + M1_PORCH) * AUDIO
        for channel in (1, 2, 0):
            for x in range(M1_WIDTH):
                a = int(scan + x * px)
                b = int(scan + (x + 1) * px)
                if b >= len(track):
                    return code, img
                f = np.median(track[a:b])
                img[y, x, channel] = np.clip((f - 1500) / 800 * 255, 0, 255)
            scan += (M1_SCAN + M1_PORCH) * AUDIO
    return code, img


def load_picture(path: str) -> np.ndarray:
    from PIL import Image
    im = Image.open(path).convert("RGB").resize((M1_WIDTH, M1_HEIGHT))
    return np.asarray(im).astype(int)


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


def keydowns(iq: np.ndarray) -> list:
    """Key-down stretches of a keyed carrier at 1 ms resolution: 10 dB under
    the peak, at least 30 ms long, as (start, end) sample indices."""
    step = RATE // 1000
    p = np.add.reduceat(np.abs(iq) ** 2, np.arange(0, len(iq), step)) / step
    on = p > 0.1 * p.max()
    marks = []
    start = None
    for i, keyed in enumerate(on):
        if keyed and start is None:
            start = i
        elif not keyed and start is not None:
            if i - start >= 30:
                marks.append((start * step, i * step))
            start = None
    if (start is not None) and (len(on) - start >= 30):
        marks.append((start * step, len(on) * step))
    return marks


def cmd_keying(args) -> None:
    iq = np.load(args.file)
    step = RATE // 1000
    p = np.add.reduceat(np.abs(iq) ** 2, np.arange(0, len(iq), step)) / step
    marks = keydowns(iq)
    if not marks:
        print("no key-down found")
        return
    on = np.zeros(len(p), dtype=bool)
    for a, b in marks:
        on[a // step:b // step] = True
    span = slice(marks[0][0] // step, marks[-1][1] // step)
    gaps = p[span][~on[span]]
    if len(gaps):
        depth = 10 * np.log10(np.median(p[span][on[span]])
                              / (np.median(gaps) + 1e-20))
        print(f"{len(marks)} key-downs, keying depth {depth:.1f} dB")
    else:
        print(f"{len(marks)} key-down, no gap 10 dB down: the keying did "
              "not reach the air")
    print("  len ms   0-2 ms   2-10 ms  10-30 ms      end  (Hz)")
    ends = []
    for a, b in marks:
        f = lowpass(discriminator(iq[a:b]), RATE // 2000)
        ms = RATE // 1000

        def med(x, y):
            return np.median(f[x * ms:y * ms])

        n = (b - a) // ms
        ends.append(med(n - 20, n - 2))
        print(f"  {n:6d} {med(0, 2):+8.0f} {med(2, 10):+9.0f} "
              f"{med(10, 30):+9.0f} {ends[-1]:+8.0f}")
    print(f"settled carrier {np.mean(ends):+.0f} Hz, "
          f"spread {np.ptp(ends):.0f} Hz between key-downs")


def cmd_fsk_check(args) -> None:
    iq = np.load(args.file)
    mag = np.abs(iq)
    on = mag > 0.3 * mag.max()
    p = 10 * np.log10(np.mean(mag[on] ** 2) + 1e-20)
    f = lowpass(discriminator(iq)[on[1:]], 20)
    print(f"carrier {p:.1f} dBFS over {on.mean() * 100:.0f}% of the capture,"
          f" deviation {np.percentile(f, 5):+.0f} .. "
          f"{np.percentile(f, 95):+.0f} Hz")


def carrier_on(iq: np.ndarray) -> np.ndarray:
    """From the first to the last 10 ms with the carrier 10 dB over the
    quietest 10 ms: a long transmission, through its fades."""
    step = RATE // 100
    power = np.array([np.mean(np.abs(iq[i:i + step]) ** 2)
                      for i in range(0, len(iq) - step, step)])
    on = np.nonzero(power > 10 * power.min())[0]
    if len(on) == 0:
        return iq
    return iq[on[0] * step:(on[-1] + 1) * step]


def cmd_sstv_rx(args) -> None:
    audio = fm_audio(carrier_on(np.load(args.file)))
    result = m1_decode(tone_track(audio))
    if result is None:
        print("no VIS header found")
        return
    code, img = result
    print(f"VIS {code} ({'Martin M1' if code == M1_VIS else 'not Martin M1'})")
    from PIL import Image
    Image.fromarray(img).save(args.out)
    print(f"picture to {args.out}")
    if args.ref:
        ref = load_picture(args.ref).astype(float)
        err = np.mean((ref - img.astype(float)) ** 2)
        psnr = 10 * np.log10(255 ** 2 / max(err, 1e-9))
        print(f"PSNR against {args.ref}: {psnr:.1f} dB")


def cmd_sstv_tx(args) -> None:
    audio = tone_audio(m1_tones(load_picture(args.picture)))
    # FM at the SDR rate: the audio held between its samples
    up = np.repeat(audio, RATE // AUDIO) * args.deviation
    phase = 2 * np.pi * np.cumsum(up) / RATE
    transmit(args, (0.7 * np.exp(1j * phase)).astype(np.complex64))
    print(f"sent {args.picture} as Martin M1, {len(audio) / AUDIO:.1f} s, "
          f"gain {args.gain} dB")


def cmd_fm_tx(args) -> None:
    """A mono WAV file as FM, its full scale at --deviation."""
    import wave
    with wave.open(args.wav) as w:
        rate = w.getframerate()
        width = w.getsampwidth()
        raw = w.readframes(w.getnframes())
        channels = w.getnchannels()
    if width != 2:
        raise SystemExit("Error: 16-bit WAV files only")
    audio = np.frombuffer(raw, dtype="<i2")[::channels] / 32768.0
    t = np.arange(int(len(audio) * RATE / rate)) / RATE
    up = np.interp(t, np.arange(len(audio)) / rate, audio)
    phase = 2 * np.pi * np.cumsum(up * args.deviation) / RATE
    transmit(args, (0.7 * np.exp(1j * phase)).astype(np.complex64))
    print(f"sent {args.wav}, {len(audio) / rate:.1f} s at "
          f"{args.deviation:.0f} Hz peak deviation, gain {args.gain} dB")


def cmd_fm_rx(args) -> None:
    """The audio of a capture as a WAV file, 1 kHz deviation at -12 dBFS."""
    import wave
    f = discriminator(carrier_on(np.load(args.file)))
    f = lowpass(f, RATE // 10000)
    t = np.arange(int(len(f) * args.rate / RATE)) * (RATE / args.rate)
    audio = np.interp(t, np.arange(len(f)), f)
    audio -= lowpass(audio, args.rate // 50)
    pcm = np.clip(audio * 8.0, -32767, 32767).astype("<i2")
    with wave.open(args.out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(args.rate)
        w.writeframes(pcm.tobytes())
    print(f"{len(pcm) / args.rate:.1f} s of audio to {args.out}")


# M17: 4FSK at 4800 symbols/s, symbol +-3 at +-2.4 kHz (M17 specification).
# tests/platform/m17_signal_tool writes 24 kHz baseband with a unit symbol
# at 1000.
M17_RATE = 24000
M17_HZ_PER_UNIT = 800.0 / 1000.0


def cmd_m17_tx(args) -> None:
    base = np.fromfile(args.baseband, dtype="<i2").astype(float)
    t = np.arange(len(base) * (RATE // M17_RATE)) / RATE
    up = np.interp(t, np.arange(len(base)) / M17_RATE, base)
    phase = 2 * np.pi * np.cumsum(up * M17_HZ_PER_UNIT) / RATE
    iq = (0.7 * np.exp(1j * phase)).astype(np.complex64)
    transmit(args, iq, args.repeat)
    print(f"sent {args.baseband}, {len(base) / M17_RATE:.2f} s, "
          f"{args.repeat} times, gain {args.gain} dB")


def cmd_m17_rx(args) -> None:
    """Discriminator output at 24 kHz, a unit symbol near 1000, as the
    m17_replay_tool reads it."""
    f = discriminator(carrier_on(np.load(args.file)))
    f = lowpass(f, RATE // M17_RATE)[::RATE // M17_RATE]
    f -= np.median(f)
    out = np.clip(f / M17_HZ_PER_UNIT, -32767, 32767).astype("<i2")
    out.tofile(args.out)
    print(f"{len(out) / M17_RATE:.1f} s of baseband to {args.out}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--device", default="type=b200")
    ap.add_argument("--port", choices=sorted(SUBDEVS), default="B",
                    help="RF port with the 433 MHz antenna on its TX/RX "
                         "connector; check it before transmitting")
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

    p = sub.add_parser("keying", help="carrier frequency through each "
                                      "key-down of a keyed capture")
    p.add_argument("file")
    p.set_defaults(func=cmd_keying)

    p = sub.add_parser("fsk-check", help="level and deviation of a capture")
    p.add_argument("file")
    p.set_defaults(func=cmd_fsk_check)

    p = sub.add_parser("sstv-rx", help="decode a Martin M1 picture "
                                       "in a capture")
    p.add_argument("--out", default="sstv.png")
    p.add_argument("--ref", default="", help="picture sent, for a PSNR")
    p.add_argument("file")
    p.set_defaults(func=cmd_sstv_rx)

    p = sub.add_parser("sstv-tx", help="send a picture as Martin M1")
    radio(p)
    p.add_argument("--deviation", type=float, default=3000.0)
    p.add_argument("--gain", type=float, default=40.0)
    p.add_argument("picture")
    p.set_defaults(func=cmd_sstv_tx)

    p = sub.add_parser("fm-tx", help="send a mono 16-bit WAV file as FM")
    radio(p)
    p.add_argument("--deviation", type=float, default=3000.0,
                   help="Hz at full scale")
    p.add_argument("--gain", type=float, default=40.0)
    p.add_argument("wav")
    p.set_defaults(func=cmd_fm_tx)

    p = sub.add_parser("fm-rx", help="audio of a capture as a WAV file")
    p.add_argument("--rate", type=int, default=48000)
    p.add_argument("file")
    p.add_argument("out")
    p.set_defaults(func=cmd_fm_rx)

    p = sub.add_parser("m17-tx", help="send M17 baseband (24 kHz s16le)")
    radio(p)
    p.add_argument("--gain", type=float, default=40.0)
    p.add_argument("--repeat", type=int, default=1)
    p.add_argument("baseband")
    p.set_defaults(func=cmd_m17_tx)

    p = sub.add_parser("m17-rx", help="M17 baseband of a capture")
    p.add_argument("file")
    p.add_argument("out")
    p.set_defaults(func=cmd_m17_rx)

    args = ap.parse_args()
    if hasattr(args, "freq"):
        args.freq *= 1e6
        check_freq(args.freq)
        args.freq += args.offset
    args.func(args)
    return 0


if __name__ == "__main__":
    sys.exit(main())
