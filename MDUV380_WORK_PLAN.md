<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 Plus 10 W: Work Plan

Revised 2026-12-24 after a survey of the reference projects and the latest
session log. Inventory:
[docs/feature-matrix.md](docs/feature-matrix.md); hardware facts:
[docs/hardware-facts.md](docs/hardware-facts.md); feature specs:
[docs/specs/](docs/specs/README.md); references and clean-room rules:
[docs/references.md](docs/references.md); state of the work:
[MDUV380_PROGRESS.md](MDUV380_PROGRESS.md).

## 1. Where we are

- **Goal:** a multi-mode OpenRTX for the TYT MD-UV390 Plus 10 W: FM, DMR,
  DMR2, M17, System Fusion and data modes, with the everyday features of the
  OpenGD77 forks (scan, dual watch, DCS, scope), modular so any feature can
  be switched off or reverted alone.
- **Base:** OpenRTX (GPL-3.0-or-later), branch `mduv3x0p`, work branch
  `mduv3x0p-features`. Not RadioFoundry, not OpenGD77.
- **Board:** MD-UV390 **Plus 10 W** (`PLATFORM_MDUV3x0P`). The user's radio
  has the M17 mod: build `openrtx_mduv3x0p_mod`. The stock build
  `openrtx_mduv3x0p` is for unmodified Plus 10 W radios. Never use a 5 W
  build (`openrtx_mduv3x0`): the swapped pins leave the display dark.
- **Current implementation (2026-12-24):** the local `mduv3x0p` branch is
  at `837c169e`. The planned M1-M13 work is implemented, including the
  littlefs storage and MTP access, settings and codeplug files, file browser,
  M12 event/shift/TX-status work, and M13 M17 extras. The menu was
  reorganized, USB Files made easier to reach, and the Tools menu added
  (calculator, simple ciphers, common utilities, unit conversion, and RF
  calculations). Firmware has a DFU-entry request; on-radio verification
  is still pending.
- **Files and configuration:** Files supports directory listings and sizes,
  `<new file>` / `<new folder>`, rename/delete, text editing, BMP viewing,
  and screenshots. USB Files (MTP) exposes the radio's real file volume, not
  a separate FAT disk. Copy BMPs to `/`; the viewer supports uncompressed
  RGB555/RGB565, 24-bit, and 32-bit BMPs up to 1024 pixels wide. Native
  screen-size artwork is 160 × 128; the viewer scales other sizes while
  preserving aspect ratio. Screenshots save as `/screens/scrNNNN.bmp`; the
  default shortcut is MONI + F1 (the radio's side-function key). Settings
  and channels/contacts/zones are editable files; settings include menu-path,
  description, range, and choice comments. USB Files imports changed files
  on exit, and Save Settings greys out with “Done” when nothing is pending.
- **UI refinements:** menu positions are remembered, text scrolling offers
  page/line/smooth modes, and Files has the two creation rows above. FM has
  Auto sql and adjustable squelch steps; the user still reports that FM
  squelch remains open. Auto sql has not been confirmed as a radio-side fix.
- **Voice recorder:** the core is merged and flashed. It records received
  M17/DMR/DMR2 frames without re-encoding, supports manual and automatic
  recording by RX/TX direction and mode, selectable Codec2/AMBE+2/WAV
  PCM/WAV µ-law formats for FM and microphone audio, playback, and direct
  transmission of matching encoded recordings without re-encoding (`.c2`
  in M17/DMR2, `.amb` in DMR). The
  portable-recorder screen, Settings > Recorder menu, and playback/send
  actions from Files are still to do.
- **Validation:** the latest merged tree built for all 14 targets and passed
  74 tests; it was flashed with approval and booted. Microphone recording,
  DMR runtime operation, and over-the-air send timing have not been verified.
- **Open radio issue:** the user still reports that FM squelch remains open.
  The Auto sql feature was tested in the emulator, but the latest session
  did not confirm that running it on the radio resolves the issue. The
  AT1846S signal-quality squelch remains future work pending register values.

### Remaining roadmap

In the current planned order:

1. Recorder screen, Settings > Recorder, and play/send recordings from Files;
   then stage 2, recording the radio's own FM transmissions.
2. USB sound-card mode for microphone/speaker and radio audio paths.
3. AT1846S signal-quality noise squelch, after verifying the required
   register values.
4. POCSAG receive/transmit (512/1200/2400 baud) and expanded fixed-code
   OOK pager/remote support.
5. Modem modes for transferring files between radios.
6. Make the full codeplug editable on-radio; settings and CSV import/export
   already exist, but this broader editing request is not complete.
7. Comprehensive on-radio help: key help on every screen and menu entry, a
   Help menu with key map/how-tos/mode guides, and spoken help.

D-STAR remains a separate later milestone and requires approval for its
vocoder dependency ([docs/specs/dstar.md](docs/specs/dstar.md)).

## 2. Rules for every milestone

- One `CONFIG_` flag per feature, its own module, one commit per layer;
  module prefix in each commit message; Co-Authored-By line; no sign-off
  (the user signs off); PRs from agents stay draft.
- Implement from `docs/specs/` and chip documents. Reference projects may be
  consulted for values and behavior, never for their code; a separate review
  compares the result with them and rewrites anything too close
  ([docs/references.md](docs/references.md)).
- Each commit builds `openrtx_mduv3x0p`, `openrtx_mduv3x0p_mod` and
  `openrtx_linux`, and passes `meson test`; size report against the budget
  (M1).
- Flashing and transmitting only with the user's explicit approval.
- Implement sequentially in one session, not with parallel agents. Keep
  helper scripts in the repository rather than scratch space.
- Docs and `MDUV380_PROGRESS.md` updated in the same commit as the code.
- `settings_t` and `stringsTable_t` only grow at the end.

## 3. Scoring and grouping

Score 1-5 each: usefulness (U), effort (E, 5 = small), risk (R, 5 = low),
resources (C, 5 = cheap). Sum out of 20.

### Must have

| Feature | U | E | R | C | Sum | Spec |
|---|---|---|---|---|---|---|
| Backup and restore | 5 | 4 | 5 | 5 | 19 | backup-restore |
| Size report | 4 | 5 | 5 | 5 | 19 | size-report |
| Review fixes (txDisable first) | 5 | 4 | 4 | 5 | 18 | review-fixes |
| RSSI / squelch in dBm | 5 | 4 | 4 | 5 | 18 | rssi-squelch-dbm |
| Scan | 5 | 3 | 4 | 5 | 17 | scan |
| DCS (done; review and air test) | 4 | 5 | 3 | 5 | 17 | dcs |
| Dual watch / A-B | 5 | 3 | 3 | 5 | 16 | dual-watch |

### Should have

| Feature | U | E | R | C | Sum | Spec |
|---|---|---|---|---|---|---|
| Tone tail elimination | 3 | 4 | 4 | 5 | 16 | tone-tail |
| Band scope (+ waterfall) | 4 | 3 | 3 | 4 | 14 | band-scope |
| Fox hunt | 3 | 4 | 5 | 5 | 17 | fox-hunt |
| Stock RX tap (data modes without the mod) | 4 | 3 | 3 | 4 | 14 | stock-rx-tap |
| HR_C6000 symbol TX + FM copy RX | 4 | 2 | 3 | 4 | 13 | hrc6000-symbol-tx, hrc6000-fm-copy |
| M17 / YSF on stock radios | 4 | 3 | 2 | 5 | 14 | digital-on-stock |
| SSTV RX | 3 | 2 | 4 | 3 | 12 | sstv-rx |
| Event log / Last heard | 3 | 3 | 3 | 4 | 13 | event-log |
| Files in flash, voice recorder | 4 | 2 | 3 | 3 | 12 | flash-files |
| Repeater shift / band plan | 3 | 4 | 5 | 5 | 17 | repeater-shift |
| TX status line | 2 | 5 | 5 | 5 | 17 | tx-status |
| M17 destinations, BERT | 3 | 3 | 4 | 4 | 14 | m17-extras |
| D-STAR | 3 | 1 | 2 | 2 | 8 | dstar |

### Experimental

- NXDN (AMBE+2 already here; RF `nxdn.md`), P25 phase 1 (needs an IMBE
  decoder: library question), DMRA AES-256 (separate build, off by default,
  legal note; [docs/specs/aes256.md](docs/specs/aes256.md)), satellites and
  Doppler, GPX track log, home screens / analog meter, 5-tone selcall.

### Rejected

- True dual receive: one AT1846S, one HR_C6000 (md-uv390-firmware README).
- P25 phase 2: TDMA H-DQPSK, the HR_C6000 has no profile for it (RF
  `modem-hrc6000.md` 10.1).
- Menu languages beyond English and Spanish, web flasher, phone link: outside
  the firmware or too costly for their use here.
- Using the TYT codec donor: we have the free AMBE+2 in `lib/openambe`.

## 4. Milestones

Each milestone builds, is testable on its own, and can be rolled back by
reverting its commits (they touch only its module plus one hook each in
shared files) or by leaving its flag undefined.

### M1. Backup, recovery, size report
- Scope: host-link backup/restore of SPI flash, security registers and the
  settings sector; `scripts/size_report.py` with a baseline; peak heap
  measurement over the host link.
- Files: `openrtx/src/core/hostlink_nvm.c`, `hostlink.c`, `nvmem_MDx.c`,
  `scripts/rtxctl.py`, `scripts/size_report.py`, `scripts/size_baseline.json`.
- Depends on: nothing. Budget: 3 KB flash, 0.5 KB RAM.
- Host tests: manifest, CRC, size parser. Radio: backup twice and compare.
- Rollback: revert its commits (part of the host link, no flag).

### M2. Review fixes
- Scope: the nine open findings in `MDUV380_PROGRESS.md` phase 4, txDisable
  first; the stashed CW keying fix.
- Files: `OpMode_POCSAG/RTTY/APRS/SSTV/CW/M17.cpp`, `threads.c`, `rtx.cpp`,
  `ui.c`, `state.c`, `hostlink.c`, `sms_history.c`.
- Budget: ≈ 1 KB. Tests: host where pure; radio: PTT into a menu stops TX.
- Rollback: one commit per finding.

### M3. Signal level, DCS, tone tail
- Scope: RSSI and squelch in dBm with per-band offset; DCS clean-room review
  and air test; tone tail elimination.
- Files: `core/rssi.c`, `radio_UV3x0.cpp`, `OpMode_FM.cpp`, `AT1846S.h`,
  ui, settings (appended).
- Depends on: M1 (backup before testing). Budget: 2 KB.
- Radio: signal generator levels; DCS against a commercial radio.
- Rollback: `CONFIG_RSSI_CAL`, `CONFIG_DCS`, `CONFIG_TONE_TAIL`.

### M4. Scan
- Scope: scan engine, activity flag from each OpMode, UI, skip list.
- Files: `core/scan.c`, `tests/unit/scan.cpp`, OpModes (one line each),
  `ui_scan.c`. Budget: 3 KB, 0.3 KB RAM.
- Depends on: M3 (squelch in dBm). Rollback: `CONFIG_SCAN`.

### M5. Dual watch and VFO B
- Files: `core/dualwatch.c`, `ui_dual.c`, settings (appended).
- Depends on: M4. Budget: 3 KB, 0.3 KB.
- Radio: FM A/B with a signal on B; DMR on one side.
- Rollback: `CONFIG_DUAL_WATCH`.

### M6. Band scope and fox hunt
- Files: `rtx/OpMode_Scope.cpp`, `ui_scope.c`, `ui_foxhunt.c`.
- Depends on: M3. Budget: 5.5 KB flash, bins on the heap.
- Radio: measure the sweep time per bin; record it in hardware-facts.
- Rollback: `CONFIG_BAND_SCOPE`, `CONFIG_FOX_HUNT`.

### M7. Stock RX tap
- Files: `stm32_i2s.cpp`, `audio_MDx.cpp`, 8 kHz decoder variants.
- Depends on: M2. Budget: 1 KB + 1 KB buffers.
- Radio (stock radio needed, or the mod radio with the stock build):
  APRS from another radio.
- Rollback: `CONFIG_RX_TAP_I2S`.

### M8. HR_C6000 symbol TX and FM copy RX
- Files: `HR_C6000.cpp/.h` (register methods), `C6000_symtx.cpp`,
  `C6000_fmrx.cpp`, `audio_MDx.cpp`.
- Depends on: M1, M2. Budget: 4 KB, 1.6 KB.
- Radio: M17 test pattern into an SDR; FM copy level and band.
- Rollback: `CONFIG_HRC6000_SYMBOLS`, `CONFIG_HRC6000_FMCOPY`.

### M9. M17 and YSF on stock radios
- Depends on: M8. Budget: 1 KB. Rollback: `CONFIG_M17_CHIP`,
  `CONFIG_YSF_CHIP`.

### M10. SSTV RX
- Depends on: M7 (stock) or the mod. Budget: 6 KB flash, framebuffer as the
  picture. Rollback: `CONFIG_SSTV_RX`.

### M11. littlefs over the whole SPI flash, logs, voice recorder — implemented
- Scope (decided 2026-12-23): littlefs (subproject) over the whole 16 MB;
  the TYT codeplug and the inbox migrated into files, PC-assisted, after a
  verified backup; logging to files first; then text files, the voice
  recorder (Codec2 3200, AMBE+2 frames) and host link `ls/get/put/rm`.
  Spec: [docs/specs/flash-files.md](docs/specs/flash-files.md).
- Files: `subprojects/littlefs.wrap`, `core/fs.c` (littlefs on the NVM API),
  `core/log.c`, the codeplug backend on files, `core/recorder.c`,
  `ui_files.c`, `hostlink.c`, `rtxctl.py`.
- Depends on: the restart bug fixed and a full backup made (M1 radio checks);
  the PC access to the volume: MTP (`docs/specs/mtp.md`, `CONFIG_USB_MTP`).
  Budget: 15 KB flash, 2 KB RAM while open.
- Host tests: the file system on a RAM device with power cuts injected.
  Radio: record and play an M17 and a DMR call.
- Rollback: `CONFIG_FLASH_FS`, `CONFIG_VOICE_RECORDER`.
- Status: filesystem, MTP access, configuration/codeplug file exchange,
  file browser, and recorder core are merged. The recorder UI and FM TX
  recording are tracked in the remaining roadmap above.

### M12. Event log, repeater shift, TX status — implemented
- Depends on: M11 (the log is a file). Budget: 5 KB.

### M13. M17 extras — implemented
- Depends on: M9 for stock radios; destinations stored as a file (M11). Budget: 5 KB.

### M14. D-STAR
- As `MDUV380_MODE_PLAN.md` section 1, after the vocoder-import approval.
  Budget: 25 KB flash, 20 KB heap while running (estimate).

### Experimental track

NXDN (after M8), AES-256 (separate build, after approval), P25 (after the
IMBE question), satellites, GPX.

## 5. Questions for the user

Kept in [MDUV380_PROGRESS.md](MDUV380_PROGRESS.md) "Open questions", most
important first.
