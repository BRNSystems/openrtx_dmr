<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M5: Dual watch / A-B VFO (branch `m5-dual-watch`)

Branch from `m4-scan` at `d4afc5b6`. Spec:
[dual watch](../specs/dual-watch.md), on the [scan](../specs/scan.md)
engine. No reference repo was opened in this session.

## Done
- core: `core/dualwatch.c` / `core/dualwatch.h` (`d7aa430d`): engine on
  `core/scan.c` as a two-entry list (0 home, 1 other side) through
  `scan_goto()`; `dualwatch_start/tick/home`, `dualwatch_listenTime()`,
  `dualwatch_sameReception()`, `dualwatch_checkSettings()` (called in
  `state_init`), `dualwatch_configFromSettings()`. Settings appended:
  `dualWatch`, `dualMode`, `dualQuiet`, `dualInterval` (100 ms units),
  `dualVfoB` (`channel_t`). `state_t` under `CONFIG_DUAL_WATCH`:
  `dualOther` (`struct dualSide`), `dualSideB`, `dualAway`,
  `dualRequest`, `dualEvent`, `dualGeneration`. Test `Dual Watch Test`.
- core: `threads.c` configures the rtx from `state.dualOther.channel`
  while `state.dualAway` is set, DMR contact and RX group included
  (`683637c5`).

## In progress
- ui: `ui/ui_dual.h` written (not committed); `ui_dual.c` and the hooks
  in `ui.c`, `ui_main.c`, `ui_menu.c`, `ui_default.h` next.

## Next step
1. ui commit (`ui_dual.c`, menu entries, MONI + `*` / MONI + `#`, top bar).
2. drivers commit: `CONFIG_DUAL_WATCH` in MD-UV3x0 and linux `hwconfig.h`.
3. host link: command 0x61 DUAL_WATCH (op byte), event 0x4B, mask bit;
   `rtxctl.py`, `test_rtxctl.py`; copy section 3.3a of `dc8552df` into
   `MDUV380_HOSTLINK.md` (`git show dc8552df -- MDUV380_HOSTLINK.md |
   git apply` applies cleanly).
4. Emulator end to end, sizes, docs.

## Build
- Scripts in `/tmp/claude-1000/s/129408056033/scratchpad/m5/`:
  `build.sh linux|test|arm|all` (devcontainer, build dirs
  `build_m5_linux`, `build_m5_arm` in the worktree); base snapshot of
  `d4afc5b6` built in `.../m5/base`.
- Base sizes (`arm-miosix-eabi-size`, text / data / bss):
  `openrtx_mduv3x0p` 407 496 / 1 976 / 56 768,
  `openrtx_mduv3x0p_mod` 438 924 / 2 000 / 73 920,
  `openrtx_mduv3x0` 407 384 / 1 976 / 56 768.
- Formatter: host `clang-format -i` on the new files only.

## Decisions
1. Side swap: the side shown keeps using `state.channel`, `vfo_channel`,
   `channel_index`, `bank`, `bank_enabled` and MAIN_VFO / MAIN_MEM, so the
   whole existing UI works unchanged on either side; the other side is
   parked in `state.dualOther` (in `state_t`, not UI state, because the
   rtx sync and the host link read it too).
2. A peek does not touch `state.channel`: the rtx sync takes the other
   side's channel while `state.dualAway` is set, so the screen and the keys
   stay on the side shown.
3. Up/down keep tuning (the spec's "up/down selects the side" would take
   the frequency and channel keys): MONI + `*` swaps A/B, MONI + `#` turns
   dual watch on/off; the user said keys can change later.
4. TX is disabled while the other side is tuned; PTT or any key brings the
   receiver home first, so TX is always on the side shown. "Switch" listens
   on the other side while the signal lasts plus the scan hang time, then
   goes home; the side shown does not change.
5. "Stay" goes home and beeps once per signal (again only after a peek that
   heard nothing).
6. Quiet time counts from the last activity at home; activity in the 90 ms
   guard after a retune home is ignored. Peeks start once home is quiet for
   the quiet time and the interval has passed since the last return.
7. No peeks when the other side receives exactly what home receives (same
   frequency, mode, RX tone or colour code), is in a mode not built or not
   detectable, or is out of band; no dual watch while home is in such a
   mode.
8. Only side B's VFO is stored (settings); side A's VFO is the stored VFO.
   The radio boots on side A's VFO, B on its VFO; the memory channel of a
   side and the side shown are not stored, as for A before.

## Open questions
1. Keys (MONI + `*`, MONI + `#`).
2. Event mask bit for 0x4B: section 3.3a does not allocate the three free
   `SET_EVENTS` bits.
3. Peek length estimates as M4 (radio check).

## Radio checks (none done; need approval to flash)
1. FM A and FM B with a signal on B: switch and stay modes, peek rate,
   no audio chop on A while A is busy.
2. PTT while peeking: no RF on B, TX on A.
3. FM A, DMR B: heap per peek, DMR detection within the peek.
