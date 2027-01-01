#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""The channel between the virtual radios of m17_net_tool.

  scripts/m17_air.py sim [--cnr DB]
  scripts/m17_air.py usrp --freq HZ [--tx] [--gain DB] [--rx-gain DB]

sim: a simulated FM channel for any number of them. They are modulated,
added up with noise, and demodulated: two at once disturb each other, and a
weak signal has the errors it has on the air.

usrp: one of them on the air with a USRP, among real radios. It transmits only
with --tx, on the free bands of sdr_test.py, and never longer than 20 s.
Needs the Python module uhd, and nobody else using the USRP.

Both listen on 127.0.0.1 only: who reaches the port can transmit. With the
USRP at another PC, forward it: ssh -L 17017:127.0.0.1:17017 user@host
Needs NumPy. See docs/specs/m17-test-net.md.
"""

import argparse
import contextlib
import socket
import struct
import sys
import threading
import time
from types import SimpleNamespace

import numpy as np

BLOCK_MS = 20
TX_AUDIO = 48000  # Samples per second of the baseband, from the radios
RX_AUDIO = 24000  # ... and to them
TX_BLOCK = TX_AUDIO * BLOCK_MS // 1000
RX_BLOCK = RX_AUDIO * BLOCK_MS // 1000
# M17::Modulator: +3 for long is 3 * 23000 * sum(rrc_taps_48k) / 10
TX_HZ = 2400 / 21837  # Deviation of one step, outer symbols 2400 Hz
RX_STEPS = 1.25  # Steps to the radio for each Hz
CHANNEL_HZ = 6250  # Half the bandwidth of the receiver
HEADER = struct.Struct("<BxHhxx")
BASEBAND, END, ABORT = 1, 2, 3
PREBUFFER = 3  # Blocks, before a transmission begins
SILENCE_DBM = -127


class Fir:
    """Low pass filter of a stream that comes in blocks."""

    def __init__(self, cutoff, rate, taps, dtype):
        n = np.arange(taps) - (taps - 1) / 2
        h = np.sinc(2 * cutoff / rate * n) * np.hamming(taps)
        self.h = (h / h.sum()).astype(np.float32)
        self.tail = np.zeros(taps - 1, dtype)

    def __call__(self, x):
        x = np.concatenate([self.tail, x])
        self.tail = x[len(x) - len(self.h) + 1:]
        return np.convolve(x, self.h, "valid")


class Modulator:
    """Baseband of a radio to FM, at a multiple of its sample rate."""

    def __init__(self, rate):
        self.up = rate // TX_AUDIO
        self.rate = rate
        self.phase = 0.0
        self.fir = Fir(TX_AUDIO * 0.4, rate, 12 * self.up + 1, np.float32)

    def __call__(self, samples):
        hz = samples.astype(np.float32) * TX_HZ
        if self.up > 1:
            stuffed = np.zeros(len(hz) * self.up, np.float32)
            stuffed[::self.up] = hz * self.up
            hz = self.fir(stuffed)
        phase = self.phase + np.cumsum(hz, dtype=np.float64) * (
            2 * np.pi / self.rate)
        self.phase = phase[-1] % (2 * np.pi)
        return np.exp(1j * phase).astype(np.complex64)


class Receiver:
    """FM to the baseband of a radio, and the level in the channel."""

    def __init__(self, rate):
        self.down = rate // TX_AUDIO
        self.channel = Fir(CHANNEL_HZ, rate, 32 * self.down + 1, np.complex64)
        self.audio = Fir(RX_AUDIO * 0.4, TX_AUDIO, 25, np.float32)
        self.last = np.complex64(1)

    def __call__(self, iq):
        iq = self.channel(iq)[::self.down]
        power = float(np.mean(np.abs(iq)**2))
        turn = np.angle(iq * np.conj(np.concatenate([[self.last], iq[:-1]])))
        self.last = iq[-1]
        hz = self.audio((turn * TX_AUDIO / (2 * np.pi)).astype(np.float32))
        samples = np.clip(hz[::2] * RX_STEPS, -32767, 32767)
        return samples.astype("<i2"), 10 * np.log10(power + 1e-20)


class Station:
    """Connection to a virtual radio."""

    def __init__(self, sock, number):
        sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        sock.settimeout(None)
        self.sock = sock
        self.number = number
        self.lock = threading.Lock()
        self.queue = np.zeros(0, np.int16)
        self.ended = False  # No more comes for what is in the queue
        self.on_air = False
        self.gaps = 0
        self.open = True
        threading.Thread(target=self.read, daemon=True).start()

    def read(self):
        stream = self.sock.makefile("rb")
        with contextlib.suppress(OSError):
            while len(head := stream.read(HEADER.size)) == HEADER.size:
                kind, count, _ = HEADER.unpack(head)
                data = stream.read(count * 2)
                with self.lock:
                    if kind == BASEBAND:
                        self.ended = False
                        self.queue = np.concatenate(
                            [self.queue, np.frombuffer(data, "<i2")])
                    elif kind == END:
                        self.ended = True
                    elif kind == ABORT:
                        self.queue = self.queue[:0]
                        self.ended = True
        self.open = False

    def take(self):
        """Next block to transmit, None while it does not."""
        with self.lock:
            have = len(self.queue)
            if not self.on_air and (have == 0 or (
                    have < PREBUFFER * TX_BLOCK and not self.ended)):
                return None
            if have == 0 and (self.ended or not self.open):
                self.on_air = False
                return None
            self.on_air = True
            block = self.queue[:TX_BLOCK]
            self.queue = self.queue[TX_BLOCK:]
            if len(block) < TX_BLOCK:
                self.gaps += not self.ended
                block = np.concatenate(
                    [block, np.zeros(TX_BLOCK - len(block), np.int16)])
            return block

    def give(self, samples, level):
        head = HEADER.pack(BASEBAND, len(samples),
                           int(np.clip(round(level), -200, 50)))
        try:
            self.sock.sendall(head + samples.tobytes())
        except OSError:
            self.open = False


class Log:
    """One line for each transmission."""

    def __init__(self):
        self.start = time.monotonic()
        self.began = {}

    def note(self, station, on):
        now = time.monotonic()
        if on and station.number not in self.began:
            self.began[station.number] = now
        elif not on and station.number in self.began:
            began = self.began.pop(station.number)
            gaps = f", {station.gaps} gaps" if station.gaps else ""
            station.gaps = 0
            print(f"{began - self.start:8.2f} radio {station.number} "
                  f"{now - began:.2f} s{gaps}", flush=True)


def accept(server, stations, limit):
    number = 0
    while True:
        sock, _ = server.accept()
        if limit and sum(s.open for s in stations) >= limit:
            print("Error: only one radio at a USRP", flush=True)
            sock.close()
            continue
        number += 1
        print(f"radio {number} is there", flush=True)
        stations.append(Station(sock, number))


def run_sim(args, stations):
    """Everybody hears everybody else, args.cnr above the noise."""
    rng = np.random.default_rng(args.seed)
    silence = np.zeros(RX_BLOCK, "<i2")
    log = Log()
    # Noise of 1 in the bandwidth of the receiver
    sigma = np.sqrt(TX_AUDIO / (2 * CHANNEL_HZ) / 2)
    gain = 10**(args.cnr / 20)
    floor = args.noise_dbm
    parts = {}
    due = time.monotonic()
    while True:
        due += BLOCK_MS / 1000
        time.sleep(max(0, due - time.monotonic()))
        sent = {}
        present = [s for s in stations if s.open]
        for s in stations[:]:
            if not s.open:
                stations.remove(s)
                print(f"radio {s.number} is gone", flush=True)
        for s in present:
            if s not in parts:
                parts[s] = (Modulator(TX_AUDIO), Receiver(TX_AUDIO))
            block = s.take()
            log.note(s, block is not None)
            if block is not None:
                sent[s] = parts[s][0](block) * gain
        for s in present:
            if s in sent:
                s.give(silence, SILENCE_DBM)
                continue
            noise = rng.normal(0, sigma, (TX_BLOCK, 2)).astype(np.float32)
            iq = noise[:, 0] + 1j * noise[:, 1]
            for signal in sent.values():
                iq = iq + signal
            samples, level = parts[s][1](iq)
            s.give(samples, level + floor)


def run_usrp(args, stations):
    """One radio on the air."""
    import sdr_test
    import uhd

    sdr_test.check_freq(args.freq)
    rate = sdr_test.RATE
    dev = sdr_test.usrp(SimpleNamespace(device=args.device, port=args.port))
    tune = uhd.types.TuneRequest(args.freq, sdr_test.LO_OFFSET)
    dev.set_rx_rate(rate)
    dev.set_rx_freq(tune)
    dev.set_rx_gain(args.rx_gain)
    dev.set_rx_antenna(sdr_test.ANTENNA)
    stream = uhd.usrp.StreamArgs("fc32", "sc16")
    tx = None
    if args.tx:
        dev.set_tx_rate(rate)
        dev.set_tx_freq(tune)
        dev.set_tx_gain(args.gain)
        dev.set_tx_antenna(sdr_test.ANTENNA)
        tx = Transmitter(dev.get_tx_stream(stream), rate, args)
    rx = dev.get_rx_stream(stream)
    command = uhd.types.StreamCMD(uhd.types.StreamMode.start_cont)
    command.stream_now = True
    rx.issue_stream_cmd(command)
    print("Ready", flush=True)
    try:
        usrp_loop(args, stations, rx, tx, rate)
    finally:
        if tx is not None:
            tx.stop()
        rx.issue_stream_cmd(
            uhd.types.StreamCMD(uhd.types.StreamMode.stop_cont))


class Transmitter:
    """The USRP's: a burst for each transmission, cut when it is too long."""

    def __init__(self, stream, rate, args):
        import uhd
        self.stream = stream
        self.modulator = Modulator(rate)
        self.amplitude = args.amplitude
        self.longest = args.max_tx * 1000 // BLOCK_MS
        self.metadata = uhd.types.TXMetadata()
        # To go on with while the next block comes
        self.start = np.zeros(2 * rate * BLOCK_MS // 1000, np.complex64)
        self.blocks = 0
        self.on = False

    def send(self, iq, end=False):
        self.metadata.end_of_burst = end
        self.stream.send(np.ascontiguousarray(iq.reshape(1, -1)),
                         self.metadata)

    def __call__(self, samples):
        """Send a block, None for none."""
        if samples is None:
            self.stop()
            self.blocks = 0
            return
        self.blocks += 1
        if self.blocks > self.longest:
            if self.on:
                print("Error: too long a transmission, cut", flush=True)
            self.stop()
            return
        if not self.on:
            self.send(self.start)
            self.on = True
        self.send((self.modulator(samples) * self.amplitude).astype(
            np.complex64))

    def stop(self):
        if self.on:
            self.send(self.start[:16], end=True)
        self.on = False


def usrp_loop(args, stations, rx, tx, rate):
    import uhd

    block = rate * BLOCK_MS // 1000
    part = np.zeros((1, rx.get_max_num_samps()), np.complex64)
    got = np.zeros(0, np.complex64)
    silence = np.zeros(RX_BLOCK, "<i2")
    receiver = Receiver(rate)
    metadata = uhd.types.RXMetadata()
    log = Log()
    while True:
        # The received samples are the clock
        while len(got) < block:
            n = rx.recv(part, metadata, 1.0)
            if metadata.error_code != uhd.types.RXMetadataErrorCode.none:
                print("USRP:", metadata.strerror(), flush=True)
            got = np.concatenate([got, part[0, :n]])
        samples, level = receiver(got[:block])
        got = got[block:]
        for s in [s for s in stations if not s.open and not s.on_air]:
            stations.remove(s)
            print(f"radio {s.number} is gone", flush=True)
        out = stations[0].take() if stations else None
        if tx is not None:
            tx(out)
        if not stations:
            continue
        log.note(stations[0], out is not None)
        if out is None:
            stations[0].give(samples, level + args.level_offset)
        else:
            stations[0].give(silence, SILENCE_DBM)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("--listen", type=int, default=17017, metavar="PORT")
    sub = parser.add_subparsers(dest="channel", required=True)
    sim = sub.add_parser("sim", help="simulated channel")
    sim.add_argument("--cnr", type=float, default=25,
                     help="signal over noise in the channel, dB")
    sim.add_argument("--noise-dbm", type=float, default=-122,
                     help="level of the noise as the radios show it")
    sim.add_argument("--seed", type=int, default=1, help="of the noise")
    usrp = sub.add_parser("usrp", help="on the air")
    usrp.add_argument("--freq", type=float, required=True, help="Hz")
    usrp.add_argument("--tx", action="store_true", help="transmit too")
    usrp.add_argument("--gain", type=float, default=30, help="TX gain, dB")
    usrp.add_argument("--rx-gain", type=float, default=35, help="dB")
    usrp.add_argument("--amplitude", type=float, default=0.5,
                      help="of the signal, 1 is full scale")
    usrp.add_argument("--level-offset", type=float, default=-60,
                      help="dBm shown for a full scale signal")
    usrp.add_argument("--max-tx", type=float, default=20,
                      help="longest transmission, s")
    usrp.add_argument("--port", choices=("A", "B"), default="B",
                      help="RF port with the antenna")
    usrp.add_argument("--device", default="", help="UHD device arguments")
    args = parser.parse_args()

    if args.channel == "usrp" and args.max_tx > 20:
        sys.exit("Error: at most 20 s")
    with socket.create_server(("127.0.0.1", args.listen)) as server:
        stations = []
        threading.Thread(
            target=accept,
            args=(server, stations, 1 if args.channel == "usrp" else 0),
            daemon=True).start()
        with contextlib.suppress(KeyboardInterrupt):
            if args.channel == "sim":
                print("Ready", flush=True)
                run_sim(args, stations)
            else:
                run_usrp(args, stations)


if __name__ == "__main__":
    main()
