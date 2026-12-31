<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# 406 MHz Distress Beacons

Ships (EPIRB), aircraft (ELT) and people (PLB) carry beacons that call the
Cospas-Sarsat satellites on 406.0 to 406.1 MHz. The radio reads their messages
in the mode SONDE. It never sends one.

**Never send such a signal on its real frequency, not even a test**: a rescue
starts, and it is a crime. Tests go over a cable, or in the 433 MHz ISM band with
the test protocols, as `scripts/gen_signals.py beacon` makes them. It writes a
file, only knows the test protocols and country 0, and cannot transmit.

What this is for: checking the self-test of an own beacon, the training
transmitters of search teams (they use a frequency of their own near the band,
which the organiser tells), and understanding a beacon that is on near by.

## Behaviour

- Mode SONDE, on the frequency of the beacon: 406.025, 406.028, 406.031, 406.037
  or 406.040 MHz, 25 kHz wide. It sends half a second every 50 seconds.
- A beacon is a received message of the kind "Beacon" ("beacon" for scripts):
  `Distress EPIRB ADCD00800440401, country 366, 43 32.0N 1 28.0E`. The 15
  digits are the number it is registered under.
- A message with the frame synchronisation of a self-test, or with a test
  protocol, starts with **TEST** in place of "Distress"; one that takes the alert
  back with "Cancelled".
- The sender is what the message tells: MMSI, call sign, 24-bit address of an
  aircraft, serial number (`S123`), or else the start of the 15 digits.
- With a position it is in the list of stations, with distance and direction.
- The same beacon gives one message in ten minutes, another if it changes from
  test to distress or finds its position. The station is renewed each time.
- Only with the audio modification, as the mode is.
- Not built: the second generation (C/S T.018, spread spectrum), the 121.5 MHz
  homing tone (it is AM), names of countries.

## Source

C/S T.001, *Specification for Cospas-Sarsat 406 MHz Distress Beacons*, issue 4,
revision 7, March 2021 (<https://www.cospas-sarsat.int>, documents): signal 2.2
and 2.3, protocols annex A, codes and the two examples annex B.

## Signal

Carrier for 160 ms, then 400 bit/s (1 %). A bit is a phase of +1.1 then -1.1
radians for a 1, the other way round for a 0, 150 us from one to the other.

| Bits | |
|---|---|
| 1-15 | ones |
| 16-24 | 000101111, in a self-test 011010000 |
| 25 | 0 short message, to bit 112; 1 long, to 144 |
| 26 | 0 location, 1 user protocol |
| 27-36 | country |
| 37-85 | protocol, identity, position |
| 86-106 | BCH (82, 61), 1001101101100111100011 |
| 107-132 | finer position and flags |
| 133-144 | BCH (38, 26), 1010100111001 |

The 15 digits are bits 26 to 85 with the position in them set to "none".
Positions are quarters of a degree (standard), 2 minutes (national), half
degrees (return link, aircraft tracking) or 4 minutes (user), with a correction
in steps of 4 seconds for all but the last.

## Can an FM receiver read it?

The discriminator gives the change of the phase: a pulse of some 2 kHz at each
change. Its sum is the phase again. Two things could spoil that: the offset of
the carrier, which adds up, and an audio path without the lowest frequencies.
Both are slow, and a biphase signal has nothing there.

Simulated before the receiver was written: phase, noise, a filter of 25 kHz, the
discriminator, 5 or 3 kHz low pass, high pass, 24 kHz. 20 bursts of 120 bits
each:

| | wrong bits at C/N0 56 | 54 | 52 | 50 dBHz |
|---|---|---|---|---|
| no high pass, on frequency | 0 | 1 | 110 | 439 |
| 20 Hz, 3 kHz off | 0 | 0 | 26 | 185 |
| 50 Hz, 3 kHz off, clock 1 % fast | 1 | 3 | 12 | 928 |
| 100 Hz | 0 | 0 | 45 | 293 |
| 12.5 kHz filter, 1 kHz off | 0 | 0 | 0 | 1 |

It works until FM itself gives up, some 10 dB of carrier over noise in 25 kHz:
about -113 dBm with a noise figure of 7 dB. Beacons near by, not what a
satellite can read.

## Receiver

`Beacon406Receiver`: for each half bit the mean phase less that of the half bit
before, as two running sums of the frequency, less 900 times the mean frequency
of the last 20 ms. That is exact in integers and nothing adds up for ever.
Decimated to 15 samples a bit it goes to `BiphaseReceiver`, which the DFM sondes
share: the pattern of 24 bits in any polarity with a tail that may be inverted
(self-test), a clock that is moved by a 30th of a bit when the slopes on both
sides of a bit between two equal ones differ, and the bits.

The codes could correct three and two bits. Two are corrected in both, so that
noise does not become a distress message: 40 hours of noise gave 4 patterns and
no message.

## Tests

`tests/unit/beacon406.cpp`: both examples of annex B, identities, positions,
every pair of wrong bits, the simulated channel above with offset, clock, high
pass, polarity, level and noise, an hour of noise, random messages, and files of
`scripts/gen_signals.py`. Not tried with a real beacon.
