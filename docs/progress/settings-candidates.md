<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Progress: settings-candidates

Branch `settings-candidates` from `mduv3x0p` at `14eac7aa`, worktree
`.claude/worktrees/settings-candidates`. Spec:
`docs/specs/settings-candidates.md` (candidates, rejected list).

Build: `scratchpad/settings/build.sh <step> ["<extra targets>"]`
(devcontainer; build dirs `build_sc_linux`, `build_sc_cm4` in the
worktree; logs in `scratchpad/settings/logs/<step>/`; scratchpad =
`/tmp/claude-1000/s/129408056033/scratchpad`). Targets: `openrtx_linux`,
meson test (suite OpenRTX), `openrtx_mduv3x0p`, `_mod`, `openrtx_mduv3x0`,
`openrtx_md3x0`, `test_rtxctl.py`, `test_size_report.py`, `size_report.py`.
Emulator: `scratchpad/settings/emu.sh "<png> <keys...>"` (host link keys
and screen; its state in `scratchpad/settings/emu/`).

Baseline (`14eac7aa`): all build, 44/44 tests; `openrtx_mduv3x0p` text
425 988 / data 2 016 / bss 68 664; `_mod` 450 328 / 2 032 / 74 272.

## Done (branch complete, ready to merge)
- docs: spec and this file (`feb6e1f0`).
- core: settings fields, defaults, boot check, MD-UV3x0 shift defaults
  (`68117242`).
- rtx: squelch hysteresis, `rtx_squelchUpdate()`, test (`23fbc2f5`).
- core + ui: S-meter scale, `rssi_sMeterLevel()`, test (`23f293d1`,
  `31d5774f`).
- core: long press time, `input_longPressMs()` (`958b2728`).
- rtx: mic gains, TX shifts (Hz), DCS tail choice in rtxStatus/dmrConfig
  (`758e81da`).
- drivers: MD-UV3x0 reads them (`CONFIG_FM_MIC_GAIN`,
  `CONFIG_TX_FREQ_SHIFT`) (`a0a718b9`).
- rtx: YSF preamble from `settings.ysfPreamble` (`2ac35f44`).
- ui: menu entries (`598cc474`).
- Every commit built alone: linux, mduv3x0p, _mod, mduv3x0, md3x0, 44/44
  tests, rtxctl and size tests. The final tree also builds mduv3x0_mod,
  mod17, gd77, dm1801, md9600, cs7000.
- Emulator: FM "Sql hyst." 1 dB → 3 dB, kept after a restart; Display
  "S-meter S9" -73/-93 dBm; Accessibility "Long press" 700 → 1500 ms;
  FM "Mic gain" -3 → -9 dB (one-off emulator build with
  `-DCONFIG_FM_MIC_GAIN`). The DMR, POCSAG, YSF and DCS tail entries exist
  only on the MD-UV3x0 (not in the emulator).

## Sizes (against `14eac7aa`)
| Image | text | data | bss |
|---|---|---|---|
| `openrtx_mduv3x0p` | 425 988 → 427 424 (+1 436) | +32 | +32 |
| `openrtx_mduv3x0p_mod` | 450 328 → 451 832 (+1 504) | +40 | +32 |

`sizeof(settings_t)` 480 → 486 B: the saved settings (and the VFO, same
block) reset to defaults once at the update.

## In progress
- (nothing)

## Next step
- Merge onto `mduv3x0p` (integration worktree). Conflicts expected at the
  end of `settings_t`/`default_settings` with branches that also append
  (M4, M5, M11): keep both groups, defaults in the same order as fields.
- Host link completion branch: expose these through 0x70 (names and
  ranges in the spec).

## Radio checks (none done; each needs the user's approval)
1. FM mic gain -12..+12 dB: deviation on an SDR or a service monitor at
   each step; default -3 dB as before.
2. DMR mic gain: audio report from another DMR radio at +3 dB (default)
   and a few steps either side.
3. Squelch hysteresis 1-4 dB: a signal near the level, does the squelch
   still flap (M3 radio check 2)?
4. DMR TX shift and POCSAG UHF TX shift: carrier frequency on a counter
   or SDR; trim to 0 Hz error.
5. DCS tail "Turn-off" against "No code": squelch tail on a commercial
   radio with DCS.
6. YSF preamble 1-8 frames: does a hotspot or repeater catch the header?
7. S-meter -93 dBm scale: a known generator level reads S9 at -93 dBm.
8. Long press 500-1500 ms: key handling and multi-tap text entry.

## Decisions
- Settings appended in one group at the end of `settings_t`: five bytes
  plus one bitfield byte (hysteresis, DCS tail, S-meter, long press).
- Menu labels and values printed as the neighbouring entries are
  (literal English), so `stringsTable_t` is unchanged.
- TX shifts carried in rtxStatus in Hz (int16), so the driver needs no
  unit; the settings keep 100 Hz units in an int8.
- The POCSAG shift is applied on UHF on every MD-UV3x0, as on the Plus
  before; its default is 0 on the 5 W, so nothing changes there.
- The FM mic gain is applied in `radio_setOpmode()` (FM, scope) and again
  in `radio_updateConfiguration()` in FM, since a setting change does not
  change the mode.
- The DMR mic gain is written where the link layer already wrote 0xE4
  (receive set-up) and when a configuration is applied.
- The squelch hysteresis uses the two spare bits of rtxStatus's first
  byte; `rtx_squelchUpdate()` is the one helper FM and SSTV call.
- One pair of UI functions edits and shows all of them (`_ui_stepTuning`,
  `_ui_getTuningValue`, by `enum tuningSetting`): the shape a 0x70 table
  can follow.
- The fox hunt S-unit text follows the S-meter scale (one call site in
  `ui_foxhunt.c`), so the screens agree.
- No settings table exists yet; the spec gives each setting a short name
  and range for the 0x70 SETTINGS command of the host link completion
  branch (not implemented here).
