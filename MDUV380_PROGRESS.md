<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV3x0: Work Progress

State of the work in [MDUV380_WORK_PLAN.md](MDUV380_WORK_PLAN.md), kept up
to date in the same commit as each change, so that work can resume from
here. Branch: `mduv3x0p-features`, from `mduv3x0p` at `3482f4d8`.

## Resume here

- **State (2026-12-23):** the plan was revised as a planning-only task
  (no code changes, nothing committed after `4a02ac7c`). The revised plan,
  the inventory and the specs are **uncommitted** in the working tree:
  `MDUV380_WORK_PLAN.md`, this file, `docs/references.md`,
  `docs/hardware-facts.md`, `docs/feature-matrix.md`, `docs/specs/*.md`.
  **Waiting for the user's approval** of the plan before any implementation.
- **Next step after approval:** milestone M1 (backup and size report), then
  M2 (the open review fixes below, txDisable first).
- **Stashed work:** `stash@{0}` "WIP review fix: CW Hell/DTMF carrier
  keying": the fix for the CW finding below, not built or committed.
  `git stash pop` when M2 starts.
- **How to implement a milestone:** read its spec in `docs/specs/`, the
  facts in `docs/hardware-facts.md` and the rules in `docs/references.md`.
  Do **not** open the reference repos in an implementation session; a
  separate review session compares the result with them.
- **Build check per commit:** in the devcontainer image
  (`ghcr.io/openrtx/openrtx-devcontainer`), build `openrtx_mduv3x0p` and
  `openrtx_mduv3x0p_mod` (cross_cm4.txt) and `openrtx_linux`, then
  `meson test`. Only build the Linux targets in the Linux build dir: a plain
  `meson compile` there also tries the ARM targets with the host compiler.
  A fresh `_mod` image built from HEAD is in `build_cm4_u/` (not flashed).
- **On-radio checks:** none done in this work; every item marked
  "radio: pending" needs a check on the MD-UV390 Plus 10 W. Flashing and
  transmitting need the user's explicit approval each time.

## Open questions

Most important first; the same list closes the plan review.

1. ~~Approve the revised plan~~: approved 2026-12-23; M1 started.
2. Is SPI flash 0xF00000-0xF3FFFF free on your radio, i.e. does the TYT
   CSV user-ID database stop below it? (The inbox writes there today.)
3. File system for the SPI flash (M11, your idea): littlefs (BSD-3-Clause,
   a library import), or our own simpler log-structured store? FatFs from
   Miosix is already in the base but suits NOR flash badly.
4. May the DCS code written while reading RadioFoundry's driver stay after a
   clean-room review, or should it be rewritten from the spec now?
5. Vocoder libraries: import mbelib-neo's AMBE 3600x2400 (D-STAR) and IMBE
   (P25) decoders (GPL-2.0-or-later, a library reuse)?
6. AES-256: build it at all (separate build, off by default)? Which AES
   implementation and licence?
7. Key bindings for scan, A/B and the scope (the macro keys 1-9 are taken).
8. Do you have a stock (unmodified) Plus 10 W to test M7-M9, or should the
   stock build be tested on your modded radio?
9. Which image was flashed when only FM and M17 showed, and does the squelch
   stay open from a fresh boot in FM or only after another mode?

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
- [x] review of `master..3482f4d8` (code-review, medium); findings below,
  each verified then fixed in its own commit
- [x] Plus: APC interpolation above 5 W runs 0..5 instead of 0..1
  (`b71e2d3a`); radio: pending
- [x] custom TX power written right-aligned into `DHR12L1` (`4a02ac7c`);
  radio: pending
- [ ] CW: Hell and DTMF sent with no RF under carrier keying (fix in
  `stash@{0}`)
- [ ] host link: 42 DMR bursts overrun the 500-byte packet buffer
- [ ] ui: FM tones taken from DMR data after the mode cycle (shared union)
- [ ] rtx: data modes keep transmitting after txDisable (safety)
- [ ] core: a messenger TX request lost by a second sync
- [ ] core: DMR RX group read by the rtx thread while the UI rewrites it
- [ ] core: settings flash erase stalls the CPU during RX
- [x] drivers: AT1846S FM registers after digital modes (`9efeb5e3`)
- [ ] ui: an RTTY message changes the RTTY settings for good
- [ ] protocols: inbox at 0xF00000 of the SPI flash may overlap the TYT
  contact database; needs the vendor flash layout

### 5-8 (first plan)

Superseded by the milestones M1-M14 of the revised plan; DCS (phase 5) is
done and continues as M3 (review, air test).

### 5. DCS
- [x] core: DCS code table and codeword (`3fd68055`), test `DCS Test`
- [x] core/ui: tone type in channel and rtxStatus, picker, display, voice
  prompts (`6c6eac9d`)
- [x] drivers: AT1846S DCS encode and decode, `CONFIG_DCS` on MD-UV3x0;
  radio: pending
- [x] drivers: TYT codeplug DCS read and write
- [ ] later: DCS turn-off code (RadioFoundry `at1846s_tx_tail()`), and a
  separate RX tone in the channel editor

### 6. Channel scan
- [ ] core scan engine, ui

### 7. Dual watch / A-B VFO
- [ ] VFO B, A/B key, dual watch on the scan engine

### 8. D-STAR
- [ ] see MDUV380_MODE_PLAN.md section 1
