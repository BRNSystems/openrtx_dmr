<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M4: Channel scan (branch `m4-scan`)

Branch from `m3-signal-dcs` at `2afe7f08` (it has the dBm squelch). Spec:
[scan](../specs/scan.md); M5 builds [dual watch](../specs/dual-watch.md)
on the same engine. No reference repo was opened in this session.

## Done
- core: `core/scan.c` (`CONFIG_SCAN`), pure logic: a list of `count`
  entries, `struct scan_ops` callbacks (`skip`, `listenTime`) into the
  owner of the list, `scan_tick(now, activity)` returns stay / tune /
  end. Resume carrier + hang, dwell, never; nuisance delete (16 per scan);
  `scan_next()`, `scan_goto()` (for dual watch), `scan_home()`. Settings
  appended (`scanResume`, `scanHang`, `scanDwell` in 100 ms,
  `scanLower`, `scanUpper` in Hz), checked in `state_init`. Test
  `Scan Engine Test` (`tests/unit/scan.cpp`, fake clock and receiver).
- rtx: `rtxStatus.rxActivity` (a padding bit), set by FM (squelch or tone
  squelch), DMR (call), M17 (lock), YSF (lock); cleared by the rtx on
  reconfiguration and outside RX; `rtx_rxActivity()`. A new RX frequency
  restarts the RSSI filter from its first reading.
- ui: `ui_scan.c` / `ui/ui_scan.h`. `*` on MAIN_VFO scans the VFO edges
  (else the band of the VFO frequency) at the VFO step; on MAIN_MEM the
  bank, or all channels up to the first empty one. While scanning: `*`
  deletes the channel for this scan and moves on, ESC ends it, any other
  key or PTT ends it (on the stop channel, or back home while seeking),
  leaving the main screen ends it. TX disabled while seeking. Top bar
  shows `SCAN`. Radio settings: Scan resume / hang / dwell / low / high.
- drivers: `CONFIG_SCAN` on MD-UV3x0 (5 W and Plus) and the Linux
  emulator.
- Listening on an FM channel with an RX tone is 250 ms (`258884ab`,
  `07496d03`).

## Tests and builds
- `meson test`: 39/39 OK (38 before + `Scan Engine Test`);
  `scripts/test_rtxctl.py`, `scripts/test_size_report.py` OK.
- Built without new warnings: `openrtx_linux`, `openrtx_mduv3x0p`,
  `openrtx_mduv3x0p_mod`, `openrtx_mduv3x0`, from snapshots of
  `bcc5889e`, `4ecaf30d`, `a96ea020`, `258884ab` and the tip; `6d804dc8`
  (flags only) was built only as part of `258884ab`.
- Size against `2afe7f08` (`arm-miosix-eabi-size`; the change column of
  `size_report.py` is against the older `scripts/size_baseline.json`):

  | Image | flash | CCM (.data + .bss) |
  |---|---|---|
  | `openrtx_mduv3x0p_mod` | +2 808 B (436 160 + 1 976 -> 438 944 + 2 000) | +368 B |
  | `openrtx_mduv3x0p` | +2 920 B | +360 B |
  | `openrtx_mduv3x0` | +2 920 B | +360 B |

  Heap unchanged. Static scan state: `struct scan` 104 B, two `channel_t`
  (home, visited) 94 B each.
- Emulator end to end (`sleep infinity`-style FIFO into `openrtx_linux`,
  `XDG_STATE_HOME` in scratch, `rtxctl.py status` polled): VFO scan steps
  about every 125 ms; stops when the emulated RSSI goes to −60 dBm; holds
  while the signal stays; resumes 2 s after it drops; ESC while seeking
  returns to the start frequency; `*` on a stop moves on; PTT on a stop
  transmits there and ends the scan. MEM scan over a six-channel codeplug
  (one RTTY channel) visits the five FM channels, skips the RTTY one,
  wraps. Screens: `SCAN` in the top bar, settings entries.

## In progress
- Nothing. All M4 code is committed.

## Next step
- Clean-room review session (compare with the references), then radio
  checks below after approval to flash.
- M5 (dual watch): build on `scan_goto()` / `scan_tick()` with a two-entry
  list; peek timing is the caller's (see Decisions 9).

## Decisions
1. Engine API: entries are positions; the owner answers `skip(pos)` and
   `listenTime(pos)` through `struct scan_ops`. The engine never reads the
   codeplug, so the same engine serves MEM, VFO and (M5) A/B lists.
2. Timing per visit: a guard of 90 ms after each retune in which activity
   is ignored (UI-to-rtx latency up to 30 ms, the skipped RSSI sample
   30 ms, one fresh rtx update), then a listening window per mode: FM
   60 ms, FM with RX tone 250 ms, DMR 360 ms, M17 160 ms, YSF 200 ms. All
   estimates; the UI ticks every 25 ms.
3. Keys (plan open question 7): `*` starts a scan on the main screens
   (unused there before), `*` during a scan is the nuisance delete, ESC
   ends it. Long presses are ignored while scanning (a long press first
   arrives as a press).
4. PTT while seeking returns to the start channel (TX is disabled while
   seeking, so nothing is sent on a passing channel); PTT on a stop
   transmits on the stop channel. Any other key behaves the same way and
   then does its usual job.
5. Resume "never" ends the scan on the channel with the signal.
6. Per-channel "skip": the TYT channel has no such field
   (`cps_data_MDUV3x0.h`, from dmrconfig: `autoscan` is "start scanning
   on this channel", the scan list index is the list to use, not
   membership). The OpenRTX bitmap in SPI flash needs a free flash area or
   the littlefs work, so it is not built in M4; the engine's `skip`
   callback is where it plugs in. Channels left out today: empty, out of
   band, a mode not built in, a mode the scan cannot detect (RTTY,
   POCSAG, OOK, CW, SSTV, APRS).
7. MEM list: the bank when banks are on, else channels 0 up to the first
   empty one, as MEM up/down navigates. VFO list: the two edges when both
   are in band and lower < upper, else the band of the VFO frequency;
   step = the VFO step; out-of-band positions are skipped; the TX offset
   of the VFO is kept.
8. Hang 0.5–10 s (0.5 s steps), dwell 1–25 s (1 s steps), both stored in
   100 ms units; edges stepped by 1 MHz (up/down) or 100 kHz
   (left/right) from the VFO frequency, `0` clears an edge. Menu labels
   are literals like the other settings entries: no `stringsTable_t`
   entries, no voice prompts.
9. Dual watch (M5) needs a home entry, a quiet time and a peek interval:
   the engine provides `scan_goto()` to put any entry under test and
   `scan_home()`, so `core/dualwatch.c` decides when to peek and calls
   `scan_tick()` for the detection; no dual watch code in M4.
10. The rx activity flag and the RSSI filter restart are not behind
    `CONFIG_SCAN`: a padding bit and a few instructions, and the filter
    restart also stops the meter lagging after a retune.

## Open questions
1. Key bindings: is `*` / `*` / ESC acceptable (plan question 7)?
2. Per-channel skip storage: where in SPI flash, or wait for littlefs?
3. Host link: no scan command or STATUS field was added, since the spec
   gives no command number; is one wanted (start/stop, state), and which
   number?
4. Mixed-mode scans switch OpModes at each step; DMR takes ≈ 41 KB of heap
   while enabled (`hardware-facts.md` 2). Is the allocate/free per visit
   acceptable, or should a scan stay within one mode?
5. Listening times and the 90 ms guard are estimates (radio check 1).
6. Should PTT while seeking stay on the passing channel instead of going
   home?
7. A priority channel (look back at one channel while scanning) is not in
   the spec; wanted?

## Radio checks (none done; need approval to flash)
1. FM scan over five channels with a signal on one: it stops on it, never
   on a neighbour of a strong channel; resumes 2 s after the carrier
   drops; measure the step rate and tune the guard and FM listen time.
2. CTCSS/DCS channel in the list: stops only with the right tone within
   250 ms of listening.
3. DMR channel: stops on a call with the channel's colour code, not on
   another colour code (unless "any CC"); mixed FM/DMR list: heap
   (`rtxctl.py memory`) and step time.
4. PTT on a stop transmits on the stop channel; PTT while seeking: no RF
   until back on the start channel.
5. VFO edge scan 144-146 MHz at 12.5 kHz; band scan without edges.
