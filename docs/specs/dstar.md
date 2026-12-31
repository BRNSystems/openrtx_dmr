<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# D-STAR

Digital voice (DV) of D-STAR, both directions, for radios with the audio
modification that brings raw FM to and from the MCU. The HR_C6000 cannot help:
its symbol modem is 4-level only ([hrc6000-symbol-tx.md](hrc6000-symbol-tx.md)).

Sources, both public, of JARL:

- **STD7.0**, `STD7_0.pdf`, Japanese. Sections and pages below are from it.
- **shogen**, `shogen.pdf`, the older English text, for the header.

Framing and modem are written from these alone. Only the vocoder is imported,
[lib/openambe](../../lib/openambe/README.md).

## Modulation

GMSK, 4800 bit/s, within 6 kHz (chapter 4). A one is the higher frequency
(Ap1.5, p. 83). Minimum shift is a quarter of the bit rate: +-1200 Hz.

**Not in the documents:** the BT of the Gaussian filter. The transmitter takes
0.5; the receive filter was chosen in a simulation with 0.5 and 0.35.

## Transmission (2.1.1 and 4.1, p. 25)

| Part | Bits | |
|---|---|---|
| Bit sync | 64 | 1010... |
| Frame sync | 15 | 111011001010000 |
| Header | 660 | Coded, below |
| Frames | 96 each | 72 voice, then 24 data, 20 ms |
| End | 72 + 48 | A voice frame, then 32 bits 1010..., 000100110101111 and 0 |

The data of the first frame and of every 21st after it is the data sync
101010101011010001101000. All bytes go least significant bit first.

**Scrambler** (Ap1.1, p. 82): x7 + x4 + 1 from all ones, the output is what is
fed back; it starts 00001110 11110010 11001001. It covers the coded header, and
each data frame anew. The voice, the syncs and the end are not scrambled.

## Header (2.1.1, 4.1.1)

| Byte | |
|---|---|
| 0 | Flag 1: 80 data, 40 through a repeater, 20 break, 10 control, 08 urgent, low three bits a code |
| 1, 2 | Flags 2 and 3, 0 |
| 3 | RPT2, destination repeater, 8 letters |
| 11 | RPT1, departure repeater, 8 letters |
| 19 | UR, called station, 8 letters |
| 27 | MY, calling station, 8 letters |
| 35 | Its suffix, 4 letters |
| 39 | Check, 2 bytes |

Without a repeater both RPT fields are `DIRECT`. Coding: two zero bits after
the 328, rate 1/2, K = 3, G1 = 1 + D + D2 first, G2 = 1 + D2; interleaver of
24 rows written by columns and sent by rows, the last column 12 long (AP3,
p. 85).

**Check** (Ap2.1, p. 84): CRC-CCITT, 0x8408 with the low bit first. **Not in
the documents:** what the register starts with, whether the result is inverted
and which byte goes first. The firmware takes the usual frame check of HDLC
(all ones, inverted, low byte first). No example in the documents confirms it:
it has to be seen on the air. A header with another check would be shown as
"header bad" and the call still plays from its first data sync.

## Data frames (chapter 6, p. 59 to 71)

Two frames after a sync make a block of 6 bytes, the first of them says what
the other five are:

| | |
|---|---|
| 3n | n bytes of text, "simple data": NMEA sentences, D-PRS |
| 40 to 43 | A quarter of the message of 20 letters |
| 5n | n bytes of the header, repeated |
| 66 | Nothing |
| 8x, 9x | Fast data: the voice frames carry data as well, and are not played |
| C2 | Code squelch, not used |

The voice frame of silence is 9E 8D 32 88 26 1A 3F 61 E8 (6.6, p. 67).

**Positions.** NMEA sentences RMC and GGA with their checksum, for the callsign
MY (6.7, p. 68), or D-PRS (6.8, p. 69): `$$CRCxxxx,` and an APRS report, its
end a CR. How the check of D-PRS is written is not in the documents either, and
their example fits no usual form of it, so the firmware takes a report whose
check fits in either byte order, with or without the CR, or that comes twice
the same.

The data frames have no error correction: a letter of a message may be wrong.

## Receiver

`protocols/DSTAR`: 24 kHz, 5 samples a bit, low pass of 21 taps. A sync is the
normalised correlation over 24 bits: the end of the bit sync with the frame
sync, or the data sync for a transmission joined late. That one counts only
when the next data sync comes in its place, 0.42 s later. The level and the
frequency error are taken from each sync.

## Settings and isolation

`CONFIG_DSTAR` in the target's `hwconfig.h`; the vocoder is that of DMR
(`core/dmr_codec.h`) with `ambeDstar_ops`.

- `dstar_tx`: 0, never send, is the default.
- `dstar_suffix`, `dstar_ur`, `dstar_rpt1`, `dstar_rpt2`, `dstar_text`.
