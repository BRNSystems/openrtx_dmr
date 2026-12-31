<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# OOK Receiver

## Behaviour

- The mode OOK also receives (`ook_rx`, on by default): remotes with a fixed
  code and sensors that key a carrier. It never sends by itself.
- The last device is on the main screen for a minute. Settings > OOK Remotes
  lists the last 12 below the presets. A **fixed code** can be saved as a preset
  from there. Nothing else can.
- **Rolling codes** (KeeLoq) are named so and no more: neither serial number nor
  code leave the decoder. Unknown frames and fixed codes within 10 s of one
  are not listed: they may be pieces of it. A damaged frame counts as a rolling code from 40 bits on.
- An unknown signal is listed when two frames in a row have the same times. The
  times of the last one can be read by the host link, to study it. No function
  sends them, or a capture.
- A device not heard for 10 s makes a reception in the event log: ID as source,
  kind as destination. Not an inbox message: sensors repeat every half minute.
- Script event `ook` ([automation.md](automation.md)).
- Only with the audio modification: the stock audio path is 300 to 3000 Hz.
  While OOK receives, the USB sound card is silent in this mode; with `ook_rx`
  off it works.

## Reader

`OokReader`, from the discriminator at 24 kHz, 25 kHz bandwidth. Without a
carrier the discriminator gives noise, with one a steady level: its offset.

1. Every 20 ms the noise level (mean size, rises fast, falls slowly) and the
   carrier's level: the most frequent value among samples that hardly differ
   from the one before.
2. Every sample near the level is evidence for a carrier, every other against
   it. Enough evidence changes the state; the change is dated back to where the
   evidence began. How near is near follows the noise, the jitter of the
   carrier and the setting `ook_rx_level` (0 to 9).

The RSSI is no second source: one reading takes over 240 us of waiting on the
software I2C ([hardware-facts.md](../hardware-facts.md), 7).

The collector joins the times to frames. Noise passes for a carrier for 80 to
200 us now and then, so a frame is tried as it is, then without marks below 130,
220 and 320 us.

### What it reads

Simulated: 40 repeats of a random EV1527 code (pulses 1:3), noise, a channel
filter of +-8 kHz, an ideal discriminator. Of 39 repeats that can count, read
correctly:

| Short pulse | Offset | 10 dB | 13 dB | 16 dB | 20 dB | 30 dB |
|---|---|---|---|---|---|---|
| 200 us | 0 | 0 | 0 | 3 | 0 | 0 |
| 250 us | 0 | 0 | 4 | 10 | 15 | 25 |
| 300 us | 0 | 2 | 2 | 14 | 16 | 27 |
| 350 us | 0 | 7 | 10 | 20 | 32 | 33 |
| 500 us | 0 | 9 | 18 | 28 | 33 | 28 |
| 250 us | 3 kHz | 0 | 1 | 5 | 14 | 10 |
| 350 us | 3 kHz | 3 | 6 | 25 | 26 | 28 |
| 500 us | 3 kHz | 5 | 12 | 24 | 28 | 33 |
| 250 us | 5 kHz | 0 | 0 | 9 | 3 | 5 |
| 350 us | 5 kHz | 0 | 3 | 12 | 17 | 28 |
| 500 us | 5 kHz | 2 | 5 | 26 | 22 | 22 |

dB: carrier over noise in the channel. So: **350 us and longer from 16 dB on,
250 us from 20 dB and near the frequency, 200 us and shorter not.** One
random code for each entry: neighbours differ by chance. Three wrong codes in
all of it. With a filter of +-4.5 kHz (12.5 kHz) it is much worse.

A real recording, 15 minutes at 8 kHz with a remote and a sensor, gave no
device, neither right nor wrong: too coarse for the remote's short pulses.
On an MD-UV390 Plus, 2026-12-31: an EV1527 code sent by an SDR was read 11 times. A
real remote was not heard in 10 minutes; sensors were not tried.

## Kinds

Without a strong checksum a message counts when it came twice within 2 s.

| Kind | Checked by | Source |
|---|---|---|
| PT2262, EV1527, rc-switch 1 to 7 | twice | waveforms of `ook.c` |
| Intertechno, Manchester | twice | the same |
| Nexus | 4 fixed bits, twice | dephiox.blogspot.com, 2013-12 |
| La Crosse TX3, TX4 | sum, parity, repeated digits | f6fbb.org, `tx3_th.php` |
| Oregon Scientific 2.1, 3.0 | sum | osengr.org, *434MHz RF Protocol Descriptions* |
| WH2 | CRC-8 | lucsmall.com, 2012-04-29 |
| SL-109H, AcuRite 0964TX | 4-bit sum, twice | osengr.org |
| AcuRite 00606TX | 8-bit hash, twice | osengr.org |
| AcuRite 00592TXR, F007TH | sum and parity, 8-bit hash | osengr.org |
| KeeLoq, kind only | shape | Microchip DS21143B |

No decoder of another project was read. Door and motion contacts, bells and
sockets mostly use the encoder chips of the first line; the code does not say
which device it is. Left out: AcuRite 00955 (no check at all), wind and rain
sensors, Oregon 1.0.

PT2262 and EV1527 send the same waveform. A frame that PT2262 can send is named
so. A preset sends the same signal in both cases.

## Host link

Command 0x72, `enum hostlinkOokOp`: status, device, times of the unknown one,
start and stop of a capture, samples and times from a position on, clear.
Positions count from the start, so a read can be repeated, and what was
overwritten shows as a gap. The capture takes 16 KB while it runs and ends when
nobody reads for 2 s. Not for scripts, nor for the web page.

`rtxctl.py ook capture FILE` writes a WAV; `ook_replay_tool FILE` (Linux build)
runs the reader and the decoders of the radio over it.

## Memory

On the heap, in the mode: receiver 5 KB, list 2 KB.
