<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M4: Channel scan (branch `m4-scan`)

Branch from `m3-signal-dcs` at `151b75e7` (it has the dBm squelch). Spec:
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
- Listening on an FM channel with an RX tone is 250 ms (`159829fb`,
  `80dc1624`).

## Tests and builds
- `meson test`: 39/39 OK (38 before + `Scan Engine Test`);
  `scripts/test_rtxctl.py`, `scripts/test_size_report.py` OK.
- Built without new warnings: `openrtx_linux`, `openrtx_mduv3x0p`,
  `openrtx_mduv3x0p_mod`, `openrtx_mduv3x0`, from snapshots of
  `13c3658e`, `cfc849a6`, `a2f98435`, `159829fb` and the tip; `4207b19e`
  (flags only) was built only as part of `159829fb`.
- Size against `151b75e7` (`arm-miosix-eabi-size`; the change column of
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

## Phase 2 (coordinator answers 1-6, then "make it a setting")
Commits on top of `a2d2d94f` (M5 builds on `a2d2d94f`; the engine API it
uses is only extended):
- `5a6914bf` core: scan: priority entry.
- `acf12eea` linux: emulator state file settings partition 512 B -> 1 KB
  (settings_t grew to 561 B and was no longer saved), build check;
  `Host Link NVM Test` follows the 1.5 kB area.
- `11a0b696` core: skip marks (`core/scan_skip.h`), priority channel,
  interval and PTT settings.
- `a03c80ee` core: `state.scanReport`, `enum scanRequest`, `EVENT_HOST`
  payload = feature group + request.
- `2de29756` ui: `*` / `#` in the channel list mark skip / priority,
  `SCAN P`, menu entries, host requests, no settings save while scanning.
- `573c65c5` core: hostlink SCAN 0x60, event 0x46, mask bit 0x20.
- `f0eefdf2` scripts: `rtxctl.py scan ...`.
- `ee36e3e6`, `638611f3` docs (host link 3.3a copied from `471fc292`).
- `25a8a511` core: guard, per-mode listen times, priority on a stop as
  settings (old values as defaults). `bf4043c6` ui: their menu entries.
  `d6f5fbe0` core: hostlink SCAN settings carry them. `6169501e`
  scripts: rtxctl options.

## Tests and builds (phase 2)
- `meson test` 39/39 at the tip; `Scan Engine Test` 24 cases / 313
  assertions; `test_rtxctl.py` 23 OK; `test_size_report.py` OK.
- All four images built at every phase-2 code commit (snapshots) and at
  the tip, no new warnings.
- Size of the tip against `151b75e7` (phase 1 + 2):

  | Image | flash (text + data) | CCM (.data + .bss) |
  |---|---|---|
  | `openrtx_mduv3x0p_mod` | +7 012 B | +616 B |
  | `openrtx_mduv3x0p` | +7 124 B | +608 B |
  | `openrtx_mduv3x0` | +7 124 B | +608 B |

  Phase 2 alone: about +4.2 KB flash, +250 B CCM (settings_t +79 B is in
  `state` and in the UI's copy of it).
- Emulator (`m4scan/emu/host2.sh`, `persist.sh`): host link start /
  EPERM (wrong screen) / EBUSY (running) / ERANGE, settings get/set,
  priority, skip get/set/clear, delete, stop; SCAN events on stop, resume
  and priority looks; a 120 s mixed FM/M17 channel scan (a mode switch
  at almost every step) with a skipped channel and a priority channel:
  stops only on FM channels with a signal, process memory flat (VmRSS
  12836 -> 12848 kB, VmData unchanged). Settings, skip marks and the
  priority survive an emulator restart.
- The Linux build does not count its heap (MEMORY answers 0), and has no
  DMR: the 41 KB DMR heap per switch is checked only on the radio
  (radio check 3).

## In progress
- Nothing. All phase-2 work is committed.

## Next step
- Report to the coordinator; then the radio checks below after approval
  to flash.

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

11. Skip storage: a list of 32 channel indexes (+1, 0 free) appended to
    `settings_t`, behind `core/scan_skip.h`. It survives a restart in the
    settings sector with no new flash area; a bitmap of all channels
    does not fit the settings. The storage-on-file-system step replaces
    the backend with a file, keeping the interface.
12. PTT while seeking is a setting, `scanPtt` (a reserved bit next to
    `scanResume`): Start (default, back to the start channel) or Stay
    (end the scan and transmit on the passing channel). On a stop PTT
    always transmits there. Menu labels are literals (no new
    `stringsTable_t` entries).
13. Priority channel: one channel (`scanPriority`, index + 1), looked at
    every `scanPriorityTime` seconds (1-30, default 2), both while
    seeking and while stopped on another channel (spec allows a look
    back). A look is one guard plus the priority channel's listen time;
    activity there stops the scan on it, with the usual resume rules;
    when it ends, the scan goes back to where it was (a stop keeps its
    remaining hang). A skipped, empty or unscannable priority channel
    is ignored. In a VFO scan the priority channel is a memory channel.
    Nuisance delete on the priority channel turns the priority off for
    this scan.
14. Host link: ops of 0x60 in `core/hostlink_scan.h`; a start is checked
    against flags the UI publishes (`SCAN_REPORT_MEM_OK` /
    `SCAN_REPORT_VFO_OK`) so the host link needs no UI screen names; the
    UI runs start / stop / delete from `EVENT_HOST`. The event is sent
    when the report generation changes (polled every 100 ms).
15. Mixed modes are scanned (FM/DMR/M17/YSF); each switch to DMR costs
    about 41 KB of heap allocated and freed (known cost).

16. Made settings instead of left open (menu and host link): the guard
    after a retune (20-300 ms, default 90), the listening time per kind
    (FM 60, FM with tone 250, DMR 360, M17 160, YSF 200; 20-1000 ms),
    whether the priority is looked at while stopped (default yes), the
    priority interval (1-30 s, default 2), PTT while seeking (start /
    stay). Not made settings: the nuisance-delete size (16, a fixed
    array in `struct scan`, a larger one costs RAM in every build) and
    the VFO step (already the VFO's step setting).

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
7. Answered by the coordinator (keys stay; skip, host link, mixed modes,
   PTT setting and priority added), questions 1-4, 6, 7 closed.
8. Event mask bit 0x20 for SCAN: other branches may allocate the same
   bit; check at merge.
9. Skip list holds 32 channels: enough until the file system backend?
10. Priority details (decision 13): interval range, look while stopped,
    VFO scans using a memory channel.

## Radio checks (none done; need approval to flash)
1. FM scan over five channels with a signal on one: it stops on it, never
   on a neighbour of a strong channel; resumes 2 s after the carrier
   drops; measure the step rate and tune the guard and FM listen time.
2. CTCSS/DCS channel in the list: stops only with the right tone within
   250 ms of listening.
3. DMR channel: stops on a call with the channel's colour code, not on
   another colour code (unless "any CC"); mixed FM/DMR list over
   minutes: lowest free heap (`rtxctl.py memory`) stays put, step time.
6. Tune the guard and listen settings (menu or `rtxctl.py scan settings
   --guard --listen-fm ...`): shortest values that still stop on a weak
   signal, per mode.
7. Priority channel with a signal while seeking and while stopped
   elsewhere, both values of "Prio. on stop"; PTT Stay while seeking
   transmits on the passing channel.
4. PTT on a stop transmits on the stop channel; PTT while seeking: no RF
   until back on the start channel.
5. VFO edge scan 144-146 MHz at 12.5 kHz; band scan without edges.
