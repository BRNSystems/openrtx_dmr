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

## Implementation (M4, `docs/progress/m4-scan.md`)
- `scan_tick(scan, now, activity)` as above; the list owner answers
  `skip(pos)` and `listenTime(pos)` through `struct scan_ops`, so the
  engine never reads the codeplug. `scan_goto()` and `scan_home()` are
  there for dual watch.
- Each visit: 90 ms guard after the retune (activity ignored), then a
  listening window per mode (FM 60 ms, FM with RX tone 250 ms, DMR
  360 ms, M17 160 ms, YSF 200 ms). Estimates.
- Keys: `*` starts (main screens), `*` while scanning deletes the channel
  for this scan, ESC ends it; PTT while seeking goes back to the start
  channel, or with the "Scan PTT: Stay" setting ends the scan there and
  transmits (TX is disabled while seeking otherwise).
- Skip: no TYT channel field; `core/scan_skip.h` holds up to 32 marked
  channels in the settings until the file system replaces the backend.
  `*` in the channel list toggles it.
- "Scan delete: Power off" makes `*` in a channel scan leave the channel out
  of every scan until the radio is turned off: up to 32 in RAM, marked `-`
  in the channel list, where `*` puts one back. When they are full, and for
  the priority channel and a VFO frequency, the delete lasts for the scan.
- Scan lists: a channel with a "Scan list" number is scanned through that
  list instead of the bank, when the list has channels that can be scanned
  (setting "Scan list: Use / Off"). The TYT and RTXC codeplugs hold only the
  number: the lists are in `/cps/scanlists.bin` (`core/scan_list.h`), 32
  channels each, edited in the channel editor ("Scan channels") or with
  `rtxctl.py scan list`. Staying on a channel outside the current bank
  leaves the bank. The lists of the factory codeplug are not imported.
- Priority: one channel (`#` in the channel list, or the menu), looked at
  every 1-30 s (default 2) while seeking and while stopped elsewhere;
  activity there stops the scan on it. It is entry `count` of the engine.
- Host link: command 0x60 SCAN with an op byte, event 0x46
  (`MDUV380_HOSTLINK.md` 3.3).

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

## Scan lists of the factory codeplug: not imported
A channel of the TYT layout names its list by number, and that number is read.
The lists themselves stay behind: no document describes where they are and how
they look. RadioFoundry's `docs/spec/codeplug-stock-tyt.md`, the source for the
other tables, leaves them out, and the backups of the test radio were made after
its flash was formatted. A guess that is wrong would fill the lists with wrong
channels. What is needed: a backup (`rtxctl.py backup`) of a radio that still has
the factory codeplug with a few known scan lists. Until then type them with
`rtxctl.py scan list`.
