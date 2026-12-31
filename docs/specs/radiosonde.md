<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Weather Balloons (RS41)

## Behaviour

- **Mode SONDE**, receive only: PTT does nothing. Tune to a sonde, 400 to
  406 MHz, and wait: an RS41 sends one frame a second.
- Every sonde heard goes in the list of Menu > APRS, by its serial number,
  with position, distance and direction from the own GPS position, and in the
  comment height, climb and ground speed. The last one is on the main screen.
- Host link: command 0x70 SONDE, `rtxctl.py sonde [--watch]`.
- Only with the audio modification (`CONFIG_MCU_AUDIO_MOD`): 4800 baud does not
  go through the voice band of a stock radio
  ([hardware-facts.md](../hardware-facts.md), 4a).
- Not received: pressure, temperature and humidity (the calibration comes in
  51 parts and the formulas are not published), other makes of sonde.

## Sources

- Frame, blocks, scrambler: B. Jossen (bazjo), *RS41 Decoding*,
  <https://github.com/bazjo/RS41_Decoding>, `README.md` and
  `RS41-SGP/RS41-SGP.md`: a description, with example data. No decoder was
  read.
- That text only says where the parity is. How the Reed-Solomon code is laid
  over the frame was worked out here from the frames published with it: of all
  layouts tried only the one below gives valid blocks, for all of them.
- Earth: WGS 84, NGA.STND.0036.

## Signal

4800 baud GFSK, NRZ, low bit of a byte first. 320 bits of 0101..., then the
frame. The first 8 bytes on the air are 10 B6 CA 11 22 96 12 F8; the whole
frame is XORed with a mask of 64 bytes, repeated.

## Frame, without the mask

| Bytes | |
|---|---|
| 0-7 | header 86 35 F4 40 93 DF 1A 60 |
| 8-31 | parity of code word 1 |
| 32-55 | parity of code word 2 |
| 56 | type: 0F frame of 320 bytes, F0 of 518 |
| 57- | blocks: id, length, data, CRC-16 low byte first |

- Reed-Solomon (255, 231) over 0x11D, roots 2^0 to 2^23: 12 wrong bytes per
  code word are corrected. Word 1 has the even bytes from 56 on, word 2 the odd
  ones. The highest coefficient is the **last** byte: message and parity are
  each read backwards. A short frame is a shortened code.
- CRC-16: polynomial 0x1021, start 0xFFFF, over the data of the block. A block
  counts only with the right CRC, so a frame with too many errors can still
  give some.

| Block | Used from it (low byte first) |
|---|---|
| 79, status | 0 frame number u16; 2 serial, 8 characters; 10 battery, 0.1 V; 13 flags u16: bit 0 in flight, bit 1 falling; 15 encryption: 3 and 4 are |
| 7B, position | 0, 4, 8 ECEF X, Y, Z s32 cm; 12, 14, 16 velocity s16 cm/s; 18 satellites |

An encrypted sonde (RS41-SGM, military) has no block 7B: it is listed with its
serial number and "Encrypted".

## Receiver

The M17 path: 24 kHz baseband, 5 samples a bit, `Correlator` and
`Synchronizer` over the 64 bits of the header, both polarities. The threshold
is 0.75 of what the signal strength around it allows. The slicing level starts
from the header and follows the signal.

Latitude and longitude come from ECEF by Bowring's formula in single precision:
right within some 5 m.
