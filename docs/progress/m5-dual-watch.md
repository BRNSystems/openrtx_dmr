<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M5: Dual watch / A-B VFO (branch `m5-dual-watch`)

Branch from `m4-scan` at `d4afc5b6`. Spec:
[dual watch](../specs/dual-watch.md), on the [scan](../specs/scan.md)
engine. No reference repo was opened in this session. `m4-scan` (tip
`8e430874`) is merged in (`52f10e3d`); `scan.c` / `scan.h` were never
changed here.

## Done
- core: `core/dualwatch.c` / `.h` (`d7aa430d`, `ad68e259`): engine on
  `core/scan.c` as a two-entry list (0 home, 1 other side) through
  `scan_goto()`; `dualwatch_start/tick/home`, `dualwatch_listenTime()`,
  `dualwatch_sameReception()`, `dualwatch_checkSettings()` (in
  `state_init`), `dualwatch_configFromSettings()`. Settings appended:
  `dualWatch`, `dualMode`, `dualQuiet`, `dualInterval`, `dualVfoB`,
  `dualHang`, `dualGuard`, `dualAlert`, `dualPtt`. `state_t` under
  `CONFIG_DUAL_WATCH`: `dualOther` (`struct dualSide`), `dualSideB`,
  `dualAway`, `dualRequest`, `dualEvent`, `dualGeneration`. Test
  `Dual Watch Test`.
- core: `threads.c` configures the rtx from `state.dualOther.channel`
  while `state.dualAway` is set, DMR contact and RX group included
  (`683637c5`).
- ui: `ui_dual.c` / `ui/ui_dual.h` (`19d3c421`, `9c56510a`): MONI + `*`
  swaps the sides, MONI + `#` dual watch on/off; peeks, hold, alert beep;
  top bar shows `A  B 433.5000` (`>` while receiving there, `!` for 5 s
  after an alert) in place of the clock when dual watch is on or B is
  shown; Settings > Radio: Dual watch, DW mode, DW quiet, DW interval,
  DW hold, DW settle, DW alert, DW PTT. Side B's VFO saved with the
  settings, side A's as the VFO.
- drivers: `CONFIG_DUAL_WATCH` on MD-UV3x0 (5 W and Plus) and linux
  (`5335e67d`).
- host link (`87c45142`, `7caba9b6`): command 0x61 DUAL_WATCH (op: 0
  status, 1 select, 2 enable, 3 get, 4 set), event 0x4B (mask 0x40);
  `rtxctl.py dual ...` with tests (`1b92b1d0`, `e1b0a60b`); docs in
  `MDUV380_HOSTLINK.md` with section 3.3a of `dc8552df` (`3548761a`).
- linux: the emulator's settings partition grew to 1536 B (`7e2388fa`):
  `settings_t` is now 588 B, past the old 512 B, so settings were not
  saved in the emulator. Same offset, so older state files still load.

- Merge of `m4-scan` (`52f10e3d`): settings_t has M4's fields (priority,
  skip slots, scan guard and listen times) then dual watch's; emulator
  settings partition: M4's macros and `sizeof(settings_t)` build check,
  1536 B at 0x200 in a 2 kB state file; host link SCAN 0x60 / 0x46 / 0x20
  and DUAL_WATCH 0x61 / 0x4B / 0x40; section 3.3a as on
  `mduv3x0p-features`; the scan tutorial is 2.11b, dual watch 2.11c.
- After the merge: `ui_scanModeBuilt()` replaces the copy in `ui_dual.c`
  (`18f61301`); peeks use the scan's listen time settings
  (`scan_channelListenSetting()`, `4fdda8f4`).

## Tests and builds
- `meson test`: 40/40 OK (with `Dual Watch Test`; `Host Link NVM Test` on
  the 2 kB area); `test_rtxctl.py` 28 OK (M4's and M5's);
  `test_size_report.py` OK. Same after the merge.
- Built without new warnings: `openrtx_linux`, `openrtx_linux_mod17`,
  `openrtx_linux_smallscreen`, `openrtx_mduv3x0p`,
  `openrtx_mduv3x0p_mod`, `openrtx_mduv3x0`. Each commit built on its own
  (the ui commit also without `CONFIG_DUAL_WATCH`).
- Sizes against `d4afc5b6` (`arm-miosix-eabi-size`, flash = text + data,
  CCM = data + bss):

  | Image | flash | CCM |
  |---|---|---|
  | `openrtx_mduv3x0p_mod` | +4 112 B (440 924 -> 445 036) | +776 B |
  | `openrtx_mduv3x0p` | +3 968 B (409 472 -> 413 440) | +776 B |
  | `openrtx_mduv3x0` | +3 968 B | +776 B |

  After the merge, against the `m4-scan` tip `8e430874`:

  | Image | flash | CCM |
  |---|---|---|
  | `openrtx_mduv3x0p_mod` | +3 976 B (445 120 -> 449 096) | +800 B |
  | `openrtx_mduv3x0p` | +4 112 B (413 676 -> 417 788) | +800 B |
  | `openrtx_mduv3x0` | +4 112 B | +800 B |

  Heap unchanged. `state` and `last_state` +296 B each (`struct
  dualSide` 194 B, settings +101 B); `settings_t` 588 B.
- Emulator end to end (`.../scratchpad/m5/emu.sh e2e.py`, FIFO into
  `openrtx_linux`, `XDG_STATE_HOME` in scratch, `rtx` status polled every
  few ms). Side A 430.000 with a CTCSS RX tone (the emulator never decodes
  tones, so only B "hears" the RSSI), side B 433.500:
  - quiet: peeks of 145 ms (90 ms settle + 60 ms FM) every 1.5 s, the first
    3 s after dual watch is turned on (MONI + `#`);
  - RSSI −60 dBm, switch: holds on B (event `hold`), stays while the
    signal lasts, home 2 s after it drops (event `home`);
  - PTT: only TX on 430.000 seen, never on B;
  - stay: back home within 90–125 ms of the peek, one `alert` per signal,
    a new one after a quiet peek;
  - DW PTT Heard: PTT while holding shows side B and transmits on 433.500;
  - same frequency and no tone on both sides: no peeks;
  - MONI + `*` swaps back and forth; settings and side B's VFO survive a
    restart. Screens: top bar, Settings > Radio entries.
  - After the merge the same run gives the same results.
  - Scan check (`emu_cps.sh scan.py`, M4's six-channel codeplug, side A on
    MEM, B on 433.500): dual watch peeks to B on MEM; during a MEM scan
    with CH3 as priority every 2 s no peek and never 433.500, the priority
    looks are reported, the RTTY channel is skipped; after the scan stops
    the peeks come back.

## In progress
- Nothing. All M5 code is committed.

## Next step
- Clean-room review session, then radio checks below after approval to
  flash.

## Decisions
1. Side swap: the side shown keeps using `state.channel`, `vfo_channel`,
   `channel_index`, `bank`, `bank_enabled` and MAIN_VFO / MAIN_MEM, so the
   existing UI works unchanged on either side; the other side is parked in
   `state.dualOther` (in `state_t`, as the rtx sync and the host link read
   it). The swap is done in place (two channels would load the UI stack).
2. A peek does not touch `state.channel`: the rtx sync takes the other
   side's channel while `state.dualAway` is set, so screen and keys stay on
   the side shown.
3. Up/down keep tuning (the spec's "up/down selects the side" would take the
   frequency and channel keys); MONI + `*` / MONI + `#` (the user: keys can
   change later).
4. TX is disabled while the other side is tuned; PTT or any key brings the
   receiver home first, so by default TX is on the side shown (spec). DW PTT
   Heard makes PTT while holding answer on the side heard instead.
5. "Switch" listens on the other side while the signal lasts plus the hold
   time; the side shown does not change.
6. Quiet time counts from the last activity at home; activity in the
   settling time after a retune is ignored. Peeks start once home is quiet
   for the quiet time and the interval has passed since the last return.
7. No peeks when the other side receives exactly what home receives (same
   frequency, mode, RX tone or colour code), is in a mode not built or not
   detectable, or is out of band; no dual watch while home is in such a
   mode, while scanning, off the main screens or while editing.
8. Only side B's VFO is stored; side A's VFO is the stored VFO. The radio
   boots on side A's VFO; the memory channel of each side and the side
   shown are not stored (as for A before).
9. The top bar shows the sides in place of the clock while dual watch is on
   or B is shown; with dual watch off and A shown, the clock.
10. Made settings (instead of questions or constants): hold time (was the
    scan hang, 2 s), settling time (was the scan guard, 90 ms, 30–500 ms),
    stay alert (once per signal / every peek / never), PTT while holding
    (side shown / side heard). With quiet time and interval, all defaults
    are today's values. Menu labels are literals, as the M4 entries: no
    `stringsTable_t` entries.
11. `ui_dual.c` is wrapped in `#ifdef CONFIG_DUAL_WATCH` because the state
    fields it uses exist only with the flag.
12. Dual watch pauses during a scan and the scan's priority is untouched;
    the peeks listen as long as the scan does (its listen time settings),
    while the settling time stays dual watch's own (DW settle).

## Open questions
1. `default_settings` is now built in code in `state_init` and
   `state_resetSettingsAndVfo` (+824 B) rather than copied from a 488 B
   table; the compiler chose it, worth a look when settings move to the
   file system.

## Radio checks (none done; need approval to flash)
1. FM A and FM B with a signal on B: switch and stay modes, peek rate, no
   audible chop on A while A is busy; tune DW settle (60 / 90 / 150 ms).
2. PTT while peeking: no RF on B, TX on A; DW PTT Heard on a hold: TX on B.
3. FM A, DMR B: heap per peek (`rtxctl.py memory`), DMR detection within
   the 450 ms peek.
4. A on a memory channel, B on the VFO; swap, restart, B's VFO kept.
