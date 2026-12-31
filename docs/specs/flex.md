<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# FLEX pagers

FLEX is the pager system that followed POCSAG. The radio receives it in the mode
POCSAG, beside POCSAG. It never sends it.

## Behaviour

- Setting `pager_rx` (Settings > POCSAG > Pagers): Both (default), POCSAG, FLEX.
  Both costs about 4 KB of heap while the mode receives.
- A page is a received message: on the screen, in the inbox, in the event log,
  of the kind "FLEX" ("flex" for scripts), to its capcode. It is in the list of
  received pages and in `/pocsag/pages.csv` as well, up to 40 characters.
- The RIC filter counts for capcodes too. `/pocsag/rics.csv` takes the long ones.
- All four modes: 1600 bit/s, 3200 with two or four levels, 6400. Channels of
  25 kHz.
- Kinds: text, numbers (all three), three digits in the vector. Of a tone only
  `(tone)` is shown, of binary, secure and unknown pages `(data)`.
- A text longer than 61 characters is several messages. A part ends and starts
  with `...`. So does a part of a text that the network sends in several frames:
  the parts are not put together. A character that was lost is `?`.
- The pages of a frame come after it, at most ten in a second, until the next
  frame ends. Others are dropped.
- Not built: pages to services, networks and temporary groups, the clock of the
  network, the check of a whole message (each word has its own), sending.
- Radios without the modification have no FLEX: their audio has no level of 0 Hz.

## Sources

- MC68175 Technical Data Sheet, revision 1 (Motorola), appendix A,
  <https://www.nxp.com/docs/en/data-sheet/MC68175.pdf>: frame A-1 to A-6,
  messages A-7 to A-16, address ranges table A-20, capcodes A-27 to A-32.
  Vectors: tables B-26 to B-33.
- PCD5008 FLEX Pager Decoder, data sheet of 1998-06-17 (Philips): the same tables
  a second time.
- S. McCulley, a FLEX decoder in software, thesis, Virginia Tech, 1997,
  chapter 2: levels 2.1, code of the words, interleaving 2.3.2.
- "Rebuilt from the air 04: FLEX, four modes", an article of the GopherTrunk
  project,
  <https://gophertrunk.org/blog/solution-postmortem/rebuilt-from-the-air-04-flex-four-modes/>:
  the codes and the marker of the synchronisation, the order and sense of its
  bits, and which symbol belongs to which phase. **No document of the maker with
  these is free.** Not one of them was tried on a signal from the air here.

## Signal

FM with two levels, +-4800 Hz, or four, +-4800 and +-1600 Hz.

| bits | mode | symbols a second | code |
|---|---|---|---|
| 1600 | two levels | 1600 | 870C |
| 3200 | two levels | 3200 | 7B18 |
| 3200 | four levels | 1600 | B068 |
| 6400 | four levels | 3200 | DEA0 |

A frame is 1.875 s, 128 of them are a cycle of 4 minutes:

| part | symbols | |
|---|---|---|
| bit synchronisation | 32 | 1010..., 1600 a second, two levels up to the sync 2 |
| code | 16 | of the mode |
| marker | 32 | A6C6AAAA |
| code, inverted | 16 | |
| bit synchronisation | 16 | |
| frame information | 32 | one word: cycle bits 4 to 7, frame bits 8 to 14 |
| sync 2 | 25 ms | at the rate of the data from here on; not used |
| data | 11 blocks of 160 ms | |

In the synchronisation the highest bit is first and a 1 is the lower frequency.
In the words the lowest bit is first and a 1 is the higher frequency.

Data are up to four phases of 1600 bit/s, each with its own pages. The first bit
of a symbol, the sign of the deviation, belongs to one phase, the second, a 1 for
the inner levels, to another. At 3200 symbols a second the next symbol has two
more.

A block has 8 words of 32 bits of each phase, sent across: bit 0 of all eight,
then bit 1.

## Words

Bits 0 to 20 are information, 21 to 30 the check of the BCH code (31, 21) with
x^10 + x^9 + x^8 + x^6 + x^5 + x^3 + 1, bit 31 makes the number of ones even.
That is the code of POCSAG. Two wrong bits are corrected.

Words with a sum (frame and block information, vectors): bits 0 to 3 are such
that the five groups of four and bit 20 add up to 15, modulo 16.

A phase has 88 words:

| words | |
|---|---|
| block information | 0: first address in bits 8, 9 (plus 1), first vector in 10 to 15 |
| addresses | one for each page, two for a long address |
| vectors | in the same order and number |
| messages | where the vectors point |

A vector: type in bits 4 to 6, first word in 7 to 13, number of words in 14 to 20
(numbers: 14 to 16, plus 1). With a long address the second word at the place of
the vector is the first one of the message.

| type | | message |
|---|---|---|
| 0, 1 | secure, instruction | not read |
| 2 | short | bits 7, 8 are 0: three digits in 9 to 20 |
| 3, 4 | numbers | digits of four bits after two of a check |
| 5 | text | see below |
| 6 | binary | not read |
| 7 | numbers | after eight bits more: message number, flags |

Digits: 0 to 9, spare, U, space, -, ], [.

A text starts with a word of its own: more follows in bit 10, number of the part
in 11 and 12, 3 for the first. Then characters of seven bits, three in a word; in
the first part a signature is in the place of the first. The end is filled with
ETX or NUL.

Capcodes of an address word a, or two, a and b (page A-30, A-31):

| a | b | capcode |
|---|---|---|
| 008001 to 1E0000 | | a - 32768 |
| 000001 to 008000 | 1F7FFF to 1FFFFE | 2068480 + a + 32768 (2097151 - b) |
| 000001 to 008000 | 1E0001 to 1F0000 | 2068480 + a + 32768 (b - 1933312) |
| 1F7FFF to 1FFFFE | 1E0001 to 1E8000 | 2068479 + a - 2064383 + 32768 (b - 1867776) |

The last range ends above 32 bits: its capcodes over 4,292,874,238, reserved, are
not read.

## Receiver

`FlexReceiver`, 24 kHz. The synchronisation is looked for at every sample with up
to 6 of its 64 bits wrong, either way up. The mean of 32 symbols is the centre,
the 48 symbols after it give the level. The half way between two symbols keeps the
clock. A frame ends early when a block has no word without a wrong bit, as noise
has. The sum of the frame information shows which way up the signal is.

`tests/unit/flex.cpp`, with signals of `scripts/gen_signals.py flex`: all modes at
every start of a sample, 100 ppm of clock, 500 Hz off, upside down, through a low
pass of 3 kHz, with noise. Down to a low pass of 2 kHz all modes were read. With
white noise in the 12 kHz before a low pass of 3 kHz, ten of ten frames were read
up to a noise of 0.92 (1600), 0.73 (3200), 0.27 (3200, four levels) and 0.18
(6400) of the full deviation. Ten minutes of noise gave no page.

In the Linux emulator a 6400 bit/s file as the received audio
(`/tmp/baseband.raw`, 24 kHz) went through the mode POCSAG into the main screen,
the inbox, the page list and the pages file. Nothing was tried on the air.
