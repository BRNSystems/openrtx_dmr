<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Dual Watch (A/B)

## Behaviour
Two independent sides, A and B, each a VFO or a channel with its own mode.
The main screen shows both; up/down selects the active side. With dual watch
on, while the active side is quiet for a set time (default 3 s), the radio
looks at the other side briefly every set interval (default 1.5 s). On a
signal there it either switches to it and stays while it lasts ("switch"),
or stays home and beeps ("stay"). TX always uses the active side.

## Interfaces
- UI state holds side B (`channel_t`); settings (appended) hold B's VFO,
  dual watch on/off, mode switch/stay, quiet time, peek interval.
- Built on `core/scan.c` as a two-entry list with a home entry and
  priority rules.

## Hardware facts
- One receiver: switching only (md-uv390-firmware README "Row watch";
  `hardware-facts.md` 1).
- Peek length must cover the slowest mode's detection: FM ≈ 60 ms, DMR up
  to 360 ms (estimates). The reference fork limits A/B to FM and DMR (TA8
  README "Known limitations").

## Edge cases
Both sides on the same frequency; one side transmit-only; the other side
in a mode not built in; DMR on both sides with different colour codes.

## Tests
Host: scan engine cases with a home entry (no peek while active side busy,
peek interval, switch/stay). Radio: FM A and FM B with a signal on B.

## Isolation
`CONFIG_DUAL_WATCH` (needs `CONFIG_SCAN`); `core/dualwatch.c` on top of
`core/scan.c`; ui in its own file `ui_dual.c`.
