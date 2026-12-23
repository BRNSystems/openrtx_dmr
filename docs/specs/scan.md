<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Scan

## Behaviour
Scan steps through the channels of the current bank (MEM), all channels, or a
VFO range (lower and upper edge, the VFO step). It stops on a signal: FM
squelch open, tone squelch open if the channel has an RX tone, a DMR call
matching the channel's colour code, an M17 or YSF sync. Resume mode (a
setting): after the carrier drops plus a hang time (default 2 s), after a
fixed dwell (default 5 s), or never. Channels marked "skip" are not visited.
A key nuisance-deletes the current channel for this scan. PTT during a stop
transmits on that channel and ends the scan. The screen shows "SCAN" and
the frequency or channel name.

## Interfaces
- Module `core/scan.c`: start(list), stop, `scan_tick(now, squelch,
  activity)` returns the next channel or "stay". Pure logic, no radio calls.
- The UI thread applies the next channel to `state.channel` and sets
  `sync_rtx` (AGENTS.md: the UI never calls the radio API).
- rtxStatus gets an activity flag that each OpMode sets when it hears its
  mode (FM: squelch; DMR: sync and CC; M17/YSF: sync).
- Settings (appended): resume mode, hang time, dwell, VFO scan edges.
- Per-channel skip: TYT channel field if one exists (check
  `cps_data_MDUV3x0.h`), else an OpenRTX bitmap in SPI flash.

## Hardware facts
- After a retune the AT1846S RSSI reads full scale for one sample: the rtx
  thread already skips it (`rtx.cpp`). Settle time before a squelch decision:
  one rtx update (30 ms) plus that skipped sample, **estimate 60 ms** per
  channel in FM; DMR needs up to one superframe to sync (360 ms,
  **estimate**).

## Edge cases
Empty list; only one channel; channel with rx_only; a channel in a mode not
built in; scan started during TX (refused); leaving the main screen stops the
scan.

## Tests
Host: `tests/unit/scan.cpp` with a fake clock and activity sequence (stop,
hang, resume, skip, nuisance delete, wrap). Radio: FM scan over five
channels with a signal on one; DMR channel stop.

## Isolation
`CONFIG_SCAN`; `core/scan.c`; commits: core + test, rtx (activity flag), ui,
docs.
