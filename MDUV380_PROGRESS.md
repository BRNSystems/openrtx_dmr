<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0: Work Progress

State of the work in [MDUV380_WORK_PLAN.md](MDUV380_WORK_PLAN.md), kept up
to date in the same commit as each change, so that work can resume from
here. Branch: `mduv3x0p-features`, from `mduv3x0p` at `3482f4d8`.

## Resume here

- **Next step:** phase 4, bug sweep.
- **Build check per commit:** in the devcontainer image
  (`ghcr.io/openrtx/openrtx-devcontainer`), build `openrtx_mduv3x0p` and
  `openrtx_mduv3x0p_mod` (cross_cm4.txt) and `openrtx_linux`, then
  `meson test -C build_linux`.
- **On-radio checks:** none done in this work; every item below marked
  "radio: pending" needs a check on an MD-UV380 Plus.

## Open questions

- Which image was flashed when only FM and M17 showed: the Info screen did
  not show `v0.2-1626-g3482f4d8`, so it was an older image.
- Does the squelch stay open from a fresh boot in FM, or only after leaving
  another mode?

## Phases

### 0. Plan and progress files
- [x] docs: add the work plan and this file

### 1. Repository hygiene
- [x] remove the `.bisect_wt` gitlink and `.bisect_run.sh`
- [x] fix the misplaced `sendAudio()` doc comment

### 2. Mode cycle
- [x] table of enabled modes for the macro key 5 cycle (no unit test: the table lives in ui.c, which tests do not link)

### 3. FM squelch
- [x] restore the AT1846S FM registers that the digital modes change
  (0x33, 0x41-0x44: FM kept the deviation and gains of M17, YSF and the
  data modes); radio: pending
- No other cause of an always-open squelch found in the code: the FM
  squelch path is master's. Check on a radio flashed with this branch,
  reading RSSI with `scripts/rtxctl.py status`.

### 4. Bug sweep
- [ ] review of `master..HEAD`, findings fixed one per commit

### 5. DCS
- [ ] core: DCS code table and codeword
- [ ] drivers: AT1846S DCS encode and decode
- [ ] channel and codeplug fields
- [ ] ui: tone picker

### 6. Channel scan
- [ ] core scan engine, ui

### 7. Dual watch / A-B VFO
- [ ] VFO B, A/B key, dual watch on the scan engine

### 8. D-STAR
- [ ] see MDUV380_MODE_PLAN.md section 1
