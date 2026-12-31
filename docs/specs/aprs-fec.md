<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# APRS With Error Correction: FX.25 and IL2P

One wrong bit loses a plain AX.25 frame. Two formats repair errors with
Reed-Solomon parity, both on the 1200 baud AFSK of APRS.

## Behaviour
- **Receive:** plain AX.25, FX.25 and IL2P are always looked for, in the APRS
  mode. What is received is handled as before: stations, messages,
  digipeater, KISS. A frame is reported once, however many ways it was read.
- **Send:** `aprs_fec` (Settings > APRS > Error correction): Off (default),
  For all (FX.25), Short (IL2P). The names of the formats are not in the
  vocabulary of the voice prompts. It applies to every frame the APRS mode sends: position,
  message, digipeater, KISS, games.
- A frame too long for an FX.25 block is sent plain.

## Sources
- FX.25: "AX.25 + FEC = FX.25" (J. Langner, WB2OSZ), a paper: frame layout,
  the tags with their block sizes, which one to choose, and a block recorded
  from the satellite POLLUX-1 or its twin with 7 wrong bytes and their places.
  "FX.25 KISS TNC development and proposed extensions" (JN1DFF and others,
  DCC 2020) has the same tags. The original draft (Stensat Group, 2006)
  could not be fetched.
- The polynomial 0x11D and the first root 1 are in neither. They follow from
  the recorded block: only with them do the errors come out at the places the
  paper gives, and the FCS of the frame fits.
- The order of the bits of the tag, lowest first, and the place of the zeros
  of a short block, between data and parity, are not in them either. Both
  were found by trying generated and transmitted packets with Dire Wolf
  1.8 (2026-12-31).
- IL2P: "IL2P Specification", draft v0.6 of 16 March 2024 (N. Carrillo,
  KK4HEJ), with its example packets.
- Reed-Solomon: BBC R&D White Paper WHP 031.

## FX.25
Flags, a tag of 64 bits, the block, a flag. The block is the AX.25 frame as it
is sent plain, with flags and stuffed bits, then flags to the end of the data
part, then the parity. All bits go out lowest first, in NRZI, so a plain
receiver reads the frame and drops the rest.

| Tag | Value | Data | Parity |
|---|---|---|---|
| 01 | B74DB7DF8A532F3E | 239 | 16 |
| 02 | 26FF60A600CC8FDE | 128 | 16 |
| 03 | C7DC0508F3D9B09E | 64 | 16 |
| 04 | 8F056EB4369660EE | 32 | 16 |
| 05 | 6E260B1AC5835FAE | 223 | 32 |
| 06 | FF94DC634F1CFF4E | 128 | 32 |
| 07 | 1EB7B9CDBC09C00E | 64 | 32 |
| 08 | DBF869BD2DBB1776 | 32 | 32 |
| 09 | 3ADB0C13DEAE2836 | 191 | 64 |
| 0A | AB69DB6A543188D6 | 128 | 64 |
| 0B | 4A4ABEC4A724B796 | 64 | 64 |

Sent are 04, 03, 06, 09, 05, 01, the first the frame fits in. A tag is
accepted with up to 8 wrong bits; noise does that once in hours, and the FCS
of the frame is still checked.

## IL2P
Alternating bits, the sync word F15E48, a header of 13 bytes and 2 of parity,
then blocks of up to 239 bytes with 16 of parity, then the FCS of the AX.25
frame in four Hamming (7,4) words. Highest bit first, no NRZI, no stuffed
bits. Roots from 0, same polynomial.

- Each block is scrambled before its parity is made: a bit sent is the data
  bit XOR those sent 4 and 9 before, the nine before a block taken as 1. This
  is the pair of shift registers drawn in the specification.
- A frame without digipeaters has its addresses, control field and PID packed
  in the header (type 1); any other is carried whole (type 0). Only UI frames
  without layer 3 are read, as in plain AX.25.
- The sync word may have one wrong bit. The check at the end is optional and
  no field says if it is there: 4 bytes are always waited for. If they do not
  fit, a block may have had at most 6 wrong bytes, and a packet without
  payload is dropped.

- The first bit of the header, reserved in v0.6, is sent as 1 with a payload:
  until v0.5 it stood for 16 bytes of parity, and Dire Wolf 1.8 still reads it.

## Receiver
Each of the 20 sampling points of the AFSK decoder looks for the tags and the
sync word in its last bits, notes where the block starts, and reads it from its
bit buffer when it is complete. Inside a block no bit is left out for a weak
tone. When the buffer is full it now keeps what an unfinished frame needs;
before, a frame across that point was lost.

Files: `core/reed_solomon`, `protocols/data/fx25`, `protocols/data/il2p`.

## Cost
On the heap in the APRS mode only: about 1.5 KB more than before. No static
RAM.

## Tests
`tests/unit/reed_solomon.cpp`, `tests/unit/aprs_fec.cpp`: the recorded FX.25
block, the IL2P examples both ways, every FX.25 format, and both formats
through modulator and decoder with bytes overwritten by noise that no plain
receiver survives.

**On the air** at 433.5 MHz, 2026-12-31: Dire Wolf read FX.25 and IL2P of the radio
without errors, and the radio read one packet of each from a pager.
