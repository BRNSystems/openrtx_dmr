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

## Implementation (M5, `docs/progress/m5-dual-watch.md`)
- The side shown keeps `state.channel` and the fields around it; the
  other side is parked in `state.dualOther`. MONI + `*` swaps them,
  MONI + `#` turns dual watch on or off (up/down keep tuning).
- A peek sets `state.dualAway`: the rtx is configured from the other side,
  TX is disabled; PTT or a key brings it home first.
- `core/dualwatch.c` drives `scan_goto()` on a two-entry list. Settings:
  on/off, switch/stay, quiet 3 s, interval 1.5 s, hold 2 s, settling
  90 ms, alert once/every/never, PTT while holding on the side shown or
  heard; side B's VFO.
- Host link: command 0x61 DUAL_WATCH, event 0x4B (`MDUV380_HOSTLINK.md`).

## Full watch: more than two channels
With `dual_list` set to a scan list (1 to 255, 0 is off), dual watch also looks at
the channels of that list, 16 at most, after the other side.

| Key | Menu | Values | Default |
|---|---|---|---|
| `dual_list` | Dual watch > DW list | Off, 1 to 255 | Off |
| `dual_round` | Dual watch > DW look at | One, All | One |

- **One**: every interval one of them in turn. Home has the same short gaps as with
  two sides; with ten channels and 1.5 s each is looked at every 15 s, so
  a short over can be missed. **All**: all of them in one go at each interval, 0.15 s
  for FM and 0.45 s for DMR each; home is not heard for so long.
- On a signal the mode of dual watch decides, as for the other side: listen
  there while it lasts, or stay and beep, and then "Once" counts for each channel
  by itself. After a signal the round goes on with the next channel.
- **TX is unchanged**: while the radio is away it cannot transmit, and the PTT
  goes home first. On a channel of the list it does so also with DW PTT set to
  Heard, which is for the two sides only: the radio never transmits on a channel
  that was not chosen by hand.
- Left out: channels marked to be skipped by the scan, modes and frequencies
  the radio has not, and those with the frequency and mode of the side shown.
- The top bar names the channel being looked at or last heard, "A >12:Relay".
- The list is read when dual watch starts on a main screen, 0.3 KB on the
  heap while it runs; a channel is read again each time it is looked at.
- Host link: STATUS has the number of the list channel tuned now or heard last
  at its end.

The engine takes the list as entries 2 and up behind home and the other side
(`dualwatch_setList()`); without a list nothing differs.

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
peek interval, switch/stay), and of the list: one and all, busy channels,
channels left out. Radio: FM A and FM B with a signal on B.

## Isolation
`CONFIG_DUAL_WATCH` (needs `CONFIG_SCAN`); `core/dualwatch.c` on top of
`core/scan.c`; ui in its own file `ui_dual.c`.
