<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV380 Plus (_mod): bugs, scan, dual watch, DCS, D-STAR

## 0. Setup for resumable work (first commit, docs only)
- Copy this plan into the repo as `MDUV380_WORK_PLAN.md` (SPDX header, linked from `MDUV380_ARCHITECTURE.md`).
- Add `MDUV380_PROGRESS.md`: one section per phase with a checkbox per commit, the commit SHA once done, test status (Linux unit tests, ARM build, on-radio check pending or done), and a "Next step" and "Open questions" block at the top that an agent reads first.
- Rule for every later commit: update the progress file and the affected doc (`MDUV380_DATA_MODES.md`, `MDUV380_MENU_TREE.md`, `MDUV380_HOSTLINK.md`, `MDUV380_ARCHITECTURE.md`) in the same commit as the code.
- Build check per commit: devcontainer image, `openrtx_mduv3x0p` + `openrtx_mduv3x0p_mod` ARM builds, `openrtx_linux` + `meson test`, as `.bisect_run.sh` does.

## 1. Repository hygiene
- Remove the `.bisect_wt` gitlink and `.bisect_run.sh` committed in "some planning" (it breaks `git submodule` and `git worktree`). Move the script to `scripts/` if worth keeping.
- Move the misplaced doc comment of `HR_Cx000::sendAudio()` (new `writeRegs`/`readRegs` were inserted between them).

## 2. Bug: only FM and M17 in the mode cycle on the radio
- Code on HEAD cycles FM, CW, SSTV, RTTY, POCSAG, OOK, APRS, M17, DMR, DMR2, YSF; a fresh `_mod` build contains all of them. FM and M17 only is exactly what master offers, so first confirm which image is flashed (Info screen version must read `v0.2-1626-g3482f4d8` or later).
- If the image is right: reproduce with a Linux build that defines the MD-UV3x0 mode macros, and check `smsReturnMode` (never initialised, restored on any `smsTxGeneration` change, ui.c:4473) and any mode reset on MEM channel reload.
- Replace the nested `#ifdef` cycle in `_ui_fsm_menuMacro` case 5 with a table of enabled modes (like `channelEditModes`), so the cycle cannot skip modes; unit test the table order.

## 3. Bug: squelch always open in FM
- Check whether `rtx_getRssi()` reads sane values after leaving DMR or M17: `AT1846S_OpMode::DMR_HRC6000` and `DMR` rewrite 0x15, 0x32, 0x33, 0x3A, 0x3C, 0x3F, 0x41-0x44, 0x48, 0x0F, 0x05, and `setOpMode(FM)` restores only 0x58 and 0x40. Restore the FM values from `AT1846S::init()` (cite source).
- Check that `radio_disableAfOutput()` survives `C6000.fmMode()` and the DAC/beep paths (reg 0x26), so FM audio is not passed while the speaker is on for a beep or prompt.
- Show RSSI and squelch threshold on the host link to debug on the radio; test with `rtxctl.py`.

## 4. Full bug sweep
- Run `/code-review` over `master..HEAD` module by module (rtx, protocols, ui, core, drivers); fix each confirmed finding as its own commit; log findings in the progress file.
- Fix compiler warnings in our own files (e.g. `ui.c:3609` packed member address) and the misindented block in `rtx.cpp` config copy.

## 5. DCS (CDCSS) on FM
- core: DCS code table and Golay(23,12) word builder (104 codes, N and I), reference RadioFoundry `core/radio/tones.c` (MIT, attribute).
- drivers: AT1846S `enableTxCdcss()/enableRxCdcss()` and detection, from the AT1846S datasheet registers (cite pages).
- Channel data: reuse `fm` tone fields with a type bit; persistent changes appended only; TYT codeplug DCS import in `cps_io_native_MDUV3x0.c`.
- ui: tone picker none / CTCSS / DCS N / DCS I; voice prompts; macro key 1-3.

## 6. Channel scan
- core: scan state machine (channel list or VFO range with step), stop on squelch open, resume after carrier drop + hang time or timeout; priority and skip flag per channel.
- rtx stays unaware: UI thread steps frequency through `sync_rtx`, respecting "UI never calls the radio API".
- ui: start/stop from the main screen, scan indicator, settings for resume mode and dwell; works in FM first, then digital modes by detection where the OpMode reports activity.

## 7. Dual watch / A-B VFO
- state: VFO B in UI state, A/B toggle key, display both frequencies (reference TA8BMO A/B screen, RadioFoundry dual watch; no code copied from OpenGD77).
- Dual watch built on the scan engine with two entries; TX on the selected VFO.

## 8. D-STAR (per `MDUV380_MODE_PLAN.md` section 1)
- lib/openambe: AMBE 3600x2400 decoder from mbelib-neo `f7b04d6`, DCT cache on the heap; D-STAR encoder path.
- core vocoder, protocols (header, voice frames, slow data, GMSK modem) with tests, `OpMode_DSTAR`, radio setup, settings appended, ui, host link, docs.

## Order and questions
- Order: 0, 1, 2, 3 (the reported bugs), 4, 5, 6, 7, 8.
- Questions: which exact image and flashing tool was used; does squelch fail on a fresh boot in FM or only after switching from another mode; is "settings appended" acceptable for VFO B and DCS, which needs a settings version bump.
