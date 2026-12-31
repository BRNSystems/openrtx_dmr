<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Repeater Shift and Band Plan

Milestone M12.

## Behaviour
- In the VFO, MONI + 0 (the macro menu's 0 key) steps the TX offset:
  simplex, +, -, simplex. The offset is the band's usual one for the region
  (600 kHz on 2 m; 7.6 MHz on 70 cm in IARU Region 1, 5 MHz in Regions 2 and
  3), or, outside those bands, the offset already set by hand
  (Settings > Radio > TX & shift > Offset, which stays as it was).
- Settings > Radio > TX & shift > Auto Shift: when the VFO's RX frequency changes (up,
  down, typed without a TX frequency), the TX frequency follows the band
  plan of the region: inside a repeater output sub-band the shift of that
  sub-band, elsewhere simplex. Off by default.
- Settings > Radio > TX & shift > Shift Region: IARU Region 1, 2 or 3 (default 1).
- A shift that puts the TX frequency outside the radio's bands is refused:
  the channel stays simplex (and the key gives the error beep).

## Band plan
Repeater output sub-bands and their shift (TX = RX + shift):

| Region | Output, MHz | Shift | Source |
|---|---|---|---|
| 1 | 145.575 - 145.800 | -600 kHz | IARU Region 1 VHF Managers Handbook, 2 m band plan (channels RV46-RV63) |
| 1 | 438.650 - 439.425 | -7.6 MHz | idem, 70 cm band plan (repeater outputs paired with 431.050 - 431.825) |
| 2 | 145.200 - 145.500 | -600 kHz | ARRL 2 m band plan |
| 2 | 146.610 - 147.000 | -600 kHz | idem |
| 2 | 147.000 - 147.400 | +600 kHz | idem |
| 2 | 147.600 - 148.000 | -600 kHz | idem |
| 2 | 442.000 - 445.000 | +5 MHz | ARRL 70 cm band plan (local practice varies) |
| 2 | 447.000 - 450.000 | -5 MHz | idem |
| 3 | 146.625 - 147.000 | -600 kHz | WIA (Australia) band plan |
| 3 | 147.025 - 147.400 | +600 kHz | idem |
| 3 | 438.000 - 440.000 | -5 MHz | WIA band plan; Japan's 439 MHz repeaters use -5 MHz too |

Lower edge included, upper edge excluded, except where the next row starts
there (147.000 in Region 2 belongs to the + row). National plans differ:
**verify** against the user's national plan; the hand offset always wins in
the key's stepping outside these bands.

## Interfaces
`core/bandplan.h` (`CONFIG_BANDPLAN`):

- `bandplan_shift(rx, region)`: the sub-band shift in Hz, 0 outside them.
- `bandplan_offset(rx, region)`: the band's usual offset, 0 outside 2 m and
  70 cm.
- `bandplan_direction(rx, tx)`: simplex, plus or minus.
- `bandplan_nextDirection(dir)`: the key's stepping order.
- `bandplan_txFrequency(rx, dir, offset)`: the TX frequency of a direction.

Settings (appended): `bandplan_region` (2 bits), `shift_auto` (1 bit).
The limit check is the caller's (UI: the band check used by the VFO; host
link: the same check as SET_FREQ).

## Hardware facts
None (frequency arithmetic).

## Tests
`tests/unit/bandplan.cpp`: the shift at each sub-band edge per region,
outside the sub-bands, the usual offsets, directions and stepping.

## Isolation
`CONFIG_BANDPLAN`; `core/bandplan.c`, the key and the auto shift in
`ui/default/ui.c`, host link op group 0x67 (`core/hostlink_shift.c`).
