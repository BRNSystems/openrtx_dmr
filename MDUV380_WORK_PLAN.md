<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 Plus 10 W: Work Plan

Revised 2026-12-23 after a survey of the reference projects. Inventory:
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
- **Done before this plan:** Plus 10 W target, DMR (HR_C6000 driver derived
  from GPL OpenGD77, free AMBE+2 in `lib/openambe`), DMR2, System Fusion DN
  (mod), RTTY, POCSAG, OOK, APRS, CW/Hell/DTMF, SSTV TX, messenger with
  inbox, host link; see `MDUV380_DATA_MODES.md`.
- **Done in this session** (`mduv3x0p-features`, 13 commits on `3482f4d8`, not pushed):
  plan and progress files; removed the committed bisect worktree; mode cycle
  from a table; AT1846S FM gains restored after digital modes; two warnings;
  DCS end to end (untested on air); Plus power interpolation above 5 W;
  custom APC scaling. A code review found 12 bugs; 3 are fixed, 9 are M2.
- **Reported by the user:** only FM and M17 in the mode cycle, squelch always
  open. The flashed image was not built from this branch (the Info screen did
  not show `v0.2-1626-g3482f4d8`); a fresh `_mod` build has every mode. The
  squelch path is master's; M3 (RSSI and squelch in dBm, with a signal
  generator) settles it.

Everything the user specified is kept: scan, dual watch, DCS and D-STAR
(phase 5-8 of the first plan), the bug sweep, plan and progress files, docs
kept current. One change is proposed: **D-STAR moves after M17 and YSF on
stock radios**, because those reuse the HR_C6000 symbol path and reach more
users, while D-STAR needs a vocoder import that needs your approval
(GPL-2.0 mbelib-neo, [docs/specs/dstar.md](docs/specs/dstar.md)).

## 2. Rules for every milestone

- One `CONFIG_` flag per feature, its own module, one commit per layer;
  module prefix in each commit message; Co-Authored-By line; no sign-off
  (the user signs off); PRs from agents stay draft.
- Implementation from `docs/specs/` and the chip documents in a session that
  does not open the reference repos; a separate review session compares the
  result with them and rewrites what is too close ([docs/references.md](docs/references.md)).
- Each commit builds `openrtx_mduv3x0p`, `openrtx_mduv3x0p_mod` and
  `openrtx_linux`, and passes `meson test`; size report against the budget
  (M1).
- Flashing and transmitting only with the user's explicit approval.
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

### M11. littlefs over the whole SPI flash, logs, voice recorder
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

### M12. Event log, repeater shift, TX status
- Depends on: M11 (the log is a file). Budget: 5 KB.

### M13. M17 extras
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
