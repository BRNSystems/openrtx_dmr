<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# NXDN

Voice calls of NXDN on conventional channels: 4800 bit/s in 6.25 kHz and
9600 bit/s in 12.5 kHz, both directions, with the AMBE+2 half rate vocoder the
firmware already has for DMR and System Fusion. For radios with the audio
modification that brings raw FM to and from the MCU.

Sources, both public, of the NXDN Forum:

- **TS 1-A**, Common Air Interface, version 1.3. All numbers below are from it
  unless they say otherwise; pages are those printed on the sheets.
- **TS 1-B**, Basic Operation, version 1.3.

Nothing was taken from another implementation.

## Modulation (3.2 to 3.6, p. 13 and 14)

| Dibit | Symbol | 4800 bit/s | 9600 bit/s |
|---|---|---|---|
| 01 | +3 | +1050 Hz | +2400 Hz |
| 00 | +1 | +350 Hz | +800 Hz |
| 10 | -1 | -350 Hz | -800 Hz |
| 11 | -3 | -1050 Hz | -2400 Hz |

(Table 3.3-1.) 2400 or 4800 symbols/s. The transmit filter is a root raised
cosine of roll-off 0.2 times sin(pi f T)/(pi f T), the receive filter the same
root raised cosine divided by it. Check of the level: the endless pattern
+3 +3 -3 -3 is a sine of 4/pi times the outer deviation, 1337 or 3056 Hz.

The filters in `protocols/NXDN` are the two formulas, 8 symbols long. The
receiver takes 5 samples a symbol: at 4800 bit/s the 24 kHz of the baseband are
halved first.

## Frame (4.4, p. 24 to 28)

192 symbols, 80 ms at 4800 and 40 ms at 9600 bit/s:

| Field | Bits | |
|---|---|---|
| FSW | 20 | Frame sync word, symbols -3 +1 -3 +3 -3 -3 +3 +3 -1 +3 (table 4.4-2) |
| LICH | 16 | What the frame holds |
| SACCH | 60 | Slow channel |
| 2 halves | 2 x 144 | Each two voice frames (VCH) of 72 bits, or a FACCH1 |

Before the first frame at least 24 bits of preamble (table 4.4-1): +3 +3 +3 -3
+3 -3 +3 +3 -3 -3 -3 +3, and before it as much +3 +3 -3 -3 as wished.

Data frames (UDCH, FACCH2) carry 348 bits in place of all after the LICH. They
are not decoded.

**Scrambler** (4.6, p. 48): a register S8 to S0 preset to 011100100, output S0,
feedback S4 xor S0 into S8. A 1 inverts the sign of the symbol. It covers the
182 symbols after the FSW and starts anew in each frame.

**LICH** (4.5.3, p. 42; tables 5.2-1 and 5.2-2, p. 51): 7 bits and an even
parity over the first four, each bit a symbol: 0 is +3, 1 is -3.

| Bits | |
|---|---|
| 6, 5 | 00 control, 01 traffic, 10 direct or conventional, 11 composite |
| 4, 3 | 00 single SACCH, 01 data, 10 SACCH of a superframe, 11 the same, idle |
| 2, 1 | A bit per half: 1 voice, 0 FACCH1 |
| 0 | 0 from a radio, 1 from a repeater |

## Coding of the SACCH and FACCH1 (4.5.2, p. 36 to 39)

| | SACCH | FACCH1 |
|---|---|---|
| Message | 8 SR + 18 bits | 80 bits |
| CRC | 6: X6+X5+X2+X+1 | 12: X12+X11+X3+X2+X+1 |
| Tail | 4 zeros | 4 zeros |
| Puncturing G1 / G2 | 111111 / 110110 | 11 / 01 |
| Interleaver, rows x columns | 5 x 12 | 9 x 16 |
| On the air | 60 | 144 |

The convolutional code is that of M17: K = 5, G1 = 1+D3+D4, G2 = 1+D+D2+D4, G1
first. The interleaver is written by rows and sent by columns (p. 45). The CRC
registers start with ones, the top bit goes first and nothing is inverted
(4.5.5, p. 46).

**SR information** (6.3, p. 81): bits 7 and 6 say which quarter of a message
the SACCH holds, 11 the first, 10, 01, 00 the last or a single one. Bits 5 to 0
are the RAN, the radio access number; 0 means none in particular.

## Messages (6.4 and 6.5)

The first octet holds two flags and the type: VCALL 0x01, TX_REL 0x08, IDLE
0x10. VCALL and TX_REL have the same start:

| Octet | |
|---|---|
| 1 | CC option: bit 7 emergency, bit 5 priority (6.5.11, p. 141) |
| 2 | Bits 7 to 5 call type: 0 broadcast, 1 group, 4 individual, 6 interconnect, 7 speed dial (6.5.12). Bits 2 to 0 voice mode: 0 is 4800 half rate, 2 is 9600 half rate, 3 is 9600 full rate (6.5.13, p. 142) |
| 3, 4 | Source unit ID |
| 5, 6 | Destination |
| 7 | VCALL: bits 7 and 6 cipher: 0 none, 1 scramble, 2 DES, 3 AES; bits 5 to 0 key ID |

IDs of units and groups are 1 to 65519 (0xFFEF), 65535 is everyone.

## A call (TS 1-B figure 4.1-7, p. 7)

Preamble, a header frame (single SACCH with IDLE, VCALL in both halves), then
superframes of four frames whose SACCHs together hold the VCALL again, and at
the end a frame with TX_REL in both halves, which may cut a superframe short.
At 9600 bit/s half rate voice fills every other frame, the first and the third
of the superframe; the others carry VCALL in both halves (p. 5).

**Voice** (7.2.1, p. 165): 49 bits every 20 ms in 72 with the same protection
and bit order as DMR. The two test vectors of that page, 1031 Hz and silence,
come out right with the DMR order.

## The receiver

- The frame sync word is found by its normalised correlation, so level, DC
  offset (a frequency error) and polarity do not matter. The next words correct
  the clock. Two words in a row lock (N5), five missed ones in a row end it
  (N7), table 5.9-3. Instead of the standard's bit errors in the word, 2 at the
  most, a quality of the correlation decides.
- A call is shown only after a message with a right CRC, and only then is there
  voice. Coming in late, that takes up to seven frames at 4800 bit/s.
- **An encrypted call is named and never played.** Neither is the full rate
  voice of 9600 bit/s, for which there is no decoder.
- Received RAN: a call with another RAN is not received; 0 takes any.
- Trunked systems: traffic channels are heard like others, control channels
  (RCCH) are ignored.

## Not done

Data calls, short messages, status messages, trunking, the encryption.

## Tests

`tests/unit/nxdn.cpp`; `scripts/dv_test.py`, written from the standard without
the C++ code, makes test calls and decodes captures. The frames of the two are
equal bit for bit. Nothing has been checked against a radio of a maker.
