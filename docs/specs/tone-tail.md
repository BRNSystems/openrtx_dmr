<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# CTCSS and DCS Tail Elimination

## Behaviour
On PTT release in FM with a TX tone, the radio keeps the carrier for a short
tail and changes the tone signal so receivers close their squelch before the
carrier drops: a CTCSS phase reversal (120° or 180°, a setting) or the DCS
turn-off code (134 Hz for ≈ 200 ms). On receive with a tone, a phase
reversal or turn-off closes the squelch at once instead of waiting for the
carrier to drop.

## Interfaces
Settings (appended): tail mode (off, 120°, 180°), tail length (ms). OpMode_FM
handles the tail as a state after TX; the AT1846S driver gets named setters.

## Hardware facts
- RF's driver switches DCS TX to a CTCSS selection for the tail
  (`at1846s.c` `at1846s_tx_tail()`, code: verify).
- CTCSS phase reversal on the AT1846S: register not known (**open**; check
  the datasheet before implementing).

## Edge cases
PTT pressed again during the tail: TX resumes without a gap. txDisable
during the tail: carrier off at once.

## Tests
Radio: a second radio with tone squelch shows no squelch tail noise.

## Isolation
`CONFIG_TONE_TAIL`; inside `OpMode_FM` and `AT1846S.h`; commits: drivers,
rtx, ui.
