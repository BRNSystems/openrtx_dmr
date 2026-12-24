<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Progress: settings-candidates

Branch `settings-candidates` from `mduv3x0p` at `14eac7aa`, worktree
`.claude/worktrees/settings-candidates`. Spec:
`docs/specs/settings-candidates.md` (candidates, rejected list).

Build: `scratchpad/settings/build.sh <step>` (devcontainer; build dirs
`build_sc_linux`, `build_sc_cm4` in the worktree; logs in
`scratchpad/settings/logs/<step>/`; scratchpad =
`/tmp/claude-1000/s/129408056033/scratchpad`). Targets: `openrtx_linux`,
meson test (suite OpenRTX), `openrtx_mduv3x0p`, `_mod`, `openrtx_mduv3x0`,
`openrtx_md3x0`, `test_rtxctl.py`, `test_size_report.py`, `size_report.py`.

Baseline (`14eac7aa`): all build, 44/44 tests; `openrtx_mduv3x0p` text
425 988 / data 2 016 / bss 68 664; `_mod` 450 328 / 2 032 / 74 272.

## Done
- docs: spec and this file (`feb6e1f0`).
- core: settings fields, defaults, boot check, MD-UV3x0 shift defaults
  (`68117242`).
- rtx: squelch hysteresis, `rtx_squelchUpdate()`, test (`23fbc2f5`).
- core + ui: S-meter scale, `rssi_sMeterLevel()`, test (`23f293d1`,
  `31d5774f`).
- core: long press time, `input_longPressMs()`.
- rtx: mic gains, TX shifts (Hz), DCS tail choice in rtxStatus/dmrConfig.
- drivers: MD-UV3x0 reads them (`CONFIG_FM_MIC_GAIN`,
  `CONFIG_TX_FREQ_SHIFT`).
- rtx: YSF preamble from `settings.ysfPreamble`.

## In progress
- (nothing)

## Next step
- ui: menu entries (FM: mic gain, sql hysteresis, DCS tail; DMR: mic
  gain, TX shift; POCSAG: TX shift; Display: S-meter; Radio: YSF
  preamble; Accessibility: long press), then emulator check, sizes.

## Decisions
- Settings appended in one group at the end of `settings_t`: five bytes
  plus one bitfield byte (hysteresis, DCS tail, S-meter, long press).
- Menu labels and values printed as the neighbouring entries are
  (literal English), so `stringsTable_t` is unchanged.
- TX shifts carried in rtxStatus in Hz (int16), so the driver needs no
  unit; the settings keep 100 Hz units in an int8.
- No settings table exists yet; the spec gives each setting a short name
  and range for the 0x70 SETTINGS command of the host link completion
  branch (not implemented here).
