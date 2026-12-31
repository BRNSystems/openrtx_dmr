<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Weather Balloons (RS41, DFM)

## Behaviour

- **Mode SONDE**, receive only: PTT does nothing. Tune to a sonde, 400 to
  406 MHz, and wait: an RS41 or a DFM
  (DFM-06, DFM-09, DFM-17 and PS-15 of Graw) tells its place about once a
  second. The mode knows by itself which one it hears.
- Every sonde heard goes in the list of Menu > APRS, by its serial number,
  with position, distance and direction from the own GPS position, and in the
  comment height, climb and ground speed. The last one is on the main screen.
- Host link: command 0x70 SONDE, `rtxctl.py sonde [--watch]`.
- Only with the audio modification (`CONFIG_MCU_AUDIO_MOD`): 4800 baud does not
  go through the voice band of a stock radio
  ([hardware-facts.md](../hardware-facts.md), 4a).
- Not received: pressure, temperature and humidity (the calibration comes in
  51 parts and the formulas are not published), the makes below.

## Other makes

Built only from public descriptions, never from the code of a decoder:

- **M10 and M20** (Meteomodem): none found that tells where in the frame the
  position, the serial number and the check are. All that is written down are
  the programs that decode them. Left out.
- **iMet-1 and iMet-4** (InterMet): the maker's own protocol document was
  published by NOAA, but its server did not answer when this was written. Left
  out until the document is at hand.

## Sources

- Frame, blocks, scrambler: B. Jossen (bazjo), *RS41 Decoding*,
  <https://github.com/bazjo/RS41_Decoding>, `README.md` and
  `RS41-SGP/RS41-SGP.md`: a description, with example data. No decoder was
  read.
- That text only says where the parity is. How the Reed-Solomon code is laid
  over the frame was worked out here from the frames published with it: of all
  layouts tried only the one below gives valid blocks, for all of them.
- Earth: WGS 84, NGA.STND.0036.
- DFM: J. Frielingsdorf, master thesis, TH Koln 2021, 3.5 and appendix A
  (<https://gist.github.com/bazjo/ae6edb27840015d92416a622c4dc305a>): the frame,
  the code and an example worked out bit by bit; and a text file with the
  meaning of the blocks and the serial numbers,
  <https://github.com/rs1729/RS/blob/master/dfm/dfm06.txt>. It lies beside
  decoders: only this text was read.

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

## DFM

2500 symbols a second of FSK, about 4 kHz of deviation, two for a bit: high then
low is a 1. The DFM-09 and later ones have it the other way round. Frames of 280
bits follow each other without a pause, 224 ms each:

| Bits | Code words | |
|---|---|---|
| 16 | | header 45CF |
| 56 | 7 | sensor block |
| 104 | 13 | data block |
| 104 | 13 | data block |

A code word is a nibble and four parity bits, extended Hamming (8, 4): the four
data bits d1 to d4 are followed by d2+d3+d4, d1+d3+d4, d1+d2+d4, d1+d2+d3. The
words of a block are the columns of a table with 8 rows, sent row by row. One
wrong bit in a word is corrected, two are found.

The last nibble of a data block tells what the other 48 bits are:

| | first 32 bits | next 16 |
|---|---|---|
| 0 | counter in the last 8 | |
| 1 | satellites | milliseconds of the minute |
| 2 | latitude, 1e-7 degrees | speed, cm/s |
| 3 | longitude, 1e-7 degrees | direction, 0.01 degrees |
| 4 | height over the ellipsoid, cm | climb, cm/s, signed |
| 8 | year 12, month 4, day 5, hour 5, minute 6 | satellites in the first 8 |

A report is complete with a block 4 after a 2 and a 3. That the satellites are
in the first 8 of block 8 was seen in the log printed in the thesis; its table
only says that they are in the block.

The first nibble of the sensor block is its channel. The highest channel, which
depends on the type, has the serial number: channel 6 (DFM-06) six decimal
digits; higher ones 16 bits and then a nibble 0 for the upper half or 1 for the
lower one. A number counts once a second block of the highest channel came, which
takes 2 to 12 seconds. Reports are held back until then, at most 30, so that one
sonde is not two in the list; a DFM without a number is called "DFM".

Receiver: `DfmReceiver`, the difference of two running sums over 10 samples, the
halves of a bit, into the `BiphaseReceiver` that the
[406 MHz beacons](beacon-406.md) use too. Any polarity. A frame with more than 16
wrong bits is refused: noise has some 45.

Tests: `tests/unit/dfm.cpp`, the example of the thesis with every single wrong bit,
the serial numbers of the text file, files of `scripts/gen_signals.py` with
noise, offset, clock error and both polarities, and half an hour of noise.
