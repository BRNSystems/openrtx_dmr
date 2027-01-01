<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# DCS (Digital-Coded Squelch)

## Behaviour
An FM channel's RX and TX tone is a CTCSS tone, a DCS code sent normal or
inverted, or off. The picker steps CTCSS → DCS N → DCS I. Names: "88.5",
"D023N", "D023I". TYT codeplugs keep DCS on read and write.

## State
Implemented in `38ebe9ab` (core codes and words, test), `2c0442fe` (tone
type in channel and rtxStatus, ui), `d3ca2d08` (AT1846S), `a27c2308`
(codeplug). Written while reading RadioFoundry's driver code: **the clean-room
review of milestone M3 must compare `core/dcs.c` and the AT1846S methods with
RF `subaudio.c` and `at1846s.c`, and rewrite them from this spec if they are
too close.**

M3 (2026-12-23, branch `m3-signal-dcs`, no reference opened): review
against this spec only. Found and fixed: the FM LED read the DCS detector
flags on channels without an RX tone. The Golay generator is now cited from
the code's definition. The comparison with RadioFoundry is still to do in
the separate review session.

## Hardware facts
- 104 standard codes; word = code (bits 8:0), marker 100 (11:9), Golay(23,12)
  parity (22:12); 023 → 0x763813 (datasheet example quoted by RF).
- AT1846S register use: see `hardware-facts.md` 5, verified on the radio.
- The AT1846S takes a DCS code only when TX or RX starts (found with an SDR,
  2026-12-31). Set the code first; `restart()` for a change in between.
- 0x4E, measured: bit 6 = 0 for 23 bits, bit 7 = 1 sends 0x4B/0x4C from bit 22
  down (and is needed for detection), bit 8 inverts.
- TYT field: none 0xFFFF, CTCSS BCD tenths of Hz, DCS octal digits with tag
  bits 15:14 = 10 normal, 11 inverted (dmrconfig `md380.c` decode_tone,
  unverified here).

## Edge cases
A VFO or codeplug written before the type existed: `cps_checkTones()` falls
back to CTCSS index 0. Other targets: no `CONFIG_DCS`, picker CTCSS only.

## Tests
Host: `tests/unit/dcs.cpp` (passing). On the air with an SDR: 023N, 023I and
754I sent without bit errors; the squelch opens for 023N or 023I only. Open:
polarity against a radio of another make; codeplug read/write round trip with the TYT CPS.

## Isolation
`CONFIG_DCS`; `core/dcs.c`; driver methods in `AT1846S.h`.

## Open
Turn-off code at TX end: done as a 134.4 Hz tail, `CONFIG_TONE_TAIL`
([tone-tail.md](tone-tail.md)), untested on air.
