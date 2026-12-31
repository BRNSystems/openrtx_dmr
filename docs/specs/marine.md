<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Ships: DSC and ATIS

Ships call each other, and for help, with a digital selective call (DSC) on
marine channel 70, 156.525 MHz. On the inland waters of the RAINWAT countries
(Rhine, Danube, Elbe and others) each transmission ends with the number of the
ship (ATIS). Both are the same signal. The radio reads them while it receives
FM. It never sends one.

**Never send a distress signal, not even a test one, on a real frequency.** A
DSC distress alert starts a rescue. Tests go over a cable, or in the 433 MHz ISM
band with an identity that is never given out (`000...`, `9000...`), as
`scripts/gen_signals.py` makes them. It writes a file and cannot transmit.

## Behaviour

- Setting `marine_rx` (Settings > Selcall > Ships): Off (default), DSC, ATIS,
  Both.
- A call is a received message: on the screen, in the inbox and in the event
  log, of the kind "DSC" ("dsc" for scripts), from the MMSI of the ship. Texts:
  `Distress: sinking 50 05N 014 25E 12:34 UTC`,
  `Distress ack: 000123456 fire, explosion ...`, `Safety to 000654321: test`,
  `Urgency to all: channel 16`.
- With a position, the ship is in the list of stations too, with its distance
  and direction. The position in a relay is that of the ship in distress.
- The same call within a minute is shown once: an alert is sent five times.
- ATIS is shown as the caller, as the other FM caller IDs, with all ten digits:
  `9244038075`.
- Squelch open or not. Any FM channel, stock radios too: the tones are
  1300 and 2100 Hz. About 0.5 KB of heap while in FM.
- Not built: the enhanced position (fractions of a minute) and the other
  expansion messages of Rec. ITU-R M.821, the call sign behind an ATIS number
  (its second letter only is in it), the slow signal of the MF and HF bands.

## Sources

- Rec. ITU-R M.493-16 (12/2023), annex 1,
  <https://www.itu.int/rec/R-REC-M.493-16-202312-I/en>: signal 1.3 and 1.4,
  symbols table A1-1, phasing 3, fields 4 to 10, sequences tables A1-4.1 to
  A1-4.10, channels table A1-5, positions tables A1-6 and A1-7.
- ETSI EN 300 698 V2.3.1, annex B (ATIS) and annex C (example),
  <https://www.etsi.org/deliver/etsi_en/300600_300699/300698/>.

## Signal

1200 bit/s, a 1 (Y) is 1300 Hz, a 0 (B) is 2100 Hz, phase modulated with an
index of 2 (ATIS 1), so in FM audio the higher tone is up to 4 dB stronger.

A symbol has ten bits: seven of the value, the lowest first, then the number of
zeros among them in three, the highest first. Every symbol is sent twice, the
second time (RX) five symbols after the first (DX):

| place | 0 to 11 | from 12 |
|---|---|---|
| DX, even | 125 six times | format, format, fields, end, check, end, end |
| RX, odd | 111 down to 106 | 105, 104, then the same as DX up to check |

The check is the exclusive or of one format, all fields and one end. An end is
117 (asks for an answer), 122 (is an answer) or 127.

| Format | Fields |
|---|---|
| 112 distress | self, nature, position, time, how to answer |
| 116 all | category, self, command, ... |
| 102 area | area (5), category, self, command, ... |
| 114 group, 120 station, 123 automatic | address, category, self, command, ... |
| 121 ATIS | identity |

For category 112 after the command: the ship in distress, nature, position,
time, how to answer; command 110 is an acknowledgement, 112 a relay. For the
others: a second command, then a channel (90, hundreds, tens and units), or
after command 121 a position. An identity is ten digits in five symbols, an MMSI
with a 0 at its end. A position is a quadrant (0 NE, 1 NW, 2 SE, 3 SW), DDMM
and DDDMM, all 9 for none.

EN 300 698 names the end once as 128, a value that seven bits cannot hold; its
table and its example have 127.

## Receiver

`ToneSlicer`, shared with the weather alerts: a filter of 7 samples per tone and
a phase-locked loop. `DscDecoder` looks at each bit for a phasing sequence: the
last 16 symbols must have 3 right ones at their places, the newest an RX one.
From there both copies are collected; a symbol with a wrong check is taken from
the other copy, and one that passes but is wrong is found by the check of the
sequence. The two together stop noise: none in 20 minutes of noise and tones in
the tests.

## Tests

`tests/unit/dsc.cpp`: the symbols of the table, the example of EN 300 698, every
kind of call, lost symbols, noise, 60 Hz off, 0.3 % clock error, tones 6 dB
apart, random symbols, and files written by `scripts/gen_signals.py`, which is
made from the documents and shares no code with the receiver.
Not tried with a real ship.
