<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 Plus 10 W: Feature Matrix

Features found in the reference projects ([references.md](references.md)),
checked against the source where the clean-room rules allow it, and what we
would do. Hardware facts are in [hardware-facts.md](hardware-facts.md),
specs in [specs/](specs/), the plan in
[MDUV380_WORK_PLAN.md](../MDUV380_WORK_PLAN.md).

Repos: **RF** RadioFoundry, **DB2OE** OpenRTX DB2OE fork, **TA8** TA8BMO,
**AES** OpenGD77-AES256, **UV390** md-uv390-firmware, **PH** Phantom,
**TW** TA2TWC, **RT3S** opengd77-rt3s-experiments. Status there: **works**
(tested on a radio per its docs), **exp** (built, partly tested), **stub**,
**claim** (README only, no source found). 5/10: runs on the 5 W and 10 W
radio. Costs are **estimates** unless marked measured. Mod: needs the M17
hardware mod.

## 1. Inventory

| Feature | Best source | Evidence | Status there | 5/10 | In our base | What we learn | Our approach | Flash / RAM / CPU (est.) | Mod | Risk |
|---|---|---|---|---|---|---|---|---|---|---|
| Full backup and restore incl. calibration and SPI flash | DB2OE (qRTX) | DB2OE `README.md` "With a PC (USB)" | works | both | partial: upstream `core/backup.c` (xmodem), host link | Back up calibration and the TYT codeplug before any flash; restore on a version downgrade | Host-link commands to read SPI flash and security registers; `rtxctl.py backup/restore` | 3 KB / 0.5 KB / – | no | low |
| Build and size report | ours | `arm-miosix-eabi-size -A` | – | both | no | – | `scripts/size_report.py` comparing against a stored baseline per target | 0 | no | low |
| RSSI in dBm, calibrated per band; squelch in dBm | DB2OE | `README.md` "Radio, display and operation" | works (one radio) | both | RSSI raw −137 dBm offset; squelch in 16 steps | Per-band offset table; squelch set on the same scale as the meter | Calibration offset per band in settings (appended); squelch level → dBm; host-link readout | 1 KB / 8 B / – | no | low |
| DCS (CDCSS) encode/decode | RF | `drivers/rf/at1846s/at1846s.c:369-467`, `subaudio.c` | works (RF boards) | both | **yes, committed** `3fd68055`..`a43fdc5f`, untested | Register use, bit reversal | Done; **needs clean-room review** (written while reading RF code) and radio test | 1.3 KB measured / 0 / – | no | med |
| CTCSS/DCS tail elimination | DB2OE, RF | DB2OE `README.md` FM; RF `at1846s.c` `at1846s_tx_tail()` | exp | both | no | Phase reversal / turn-off code at TX end | OpMode_FM sends 120°/180° reversal or DCS turn-off for ≈ 200 ms before PA off | 0.5 KB / – / – | no | low |
| Channel / bank / VFO scan | DB2OE, RF, TA8 | DB2OE README "Scan"; RF `core/radio/radio_sm.c` | works | both | `rtxStatus.scan` bit only | Stop on squelch, resume timers, skip | UI-thread scan engine stepping `state.channel` through `sync_rtx` | 3 KB / 0.3 KB / low | no | low |
| Dual watch (A/B), fast switching | UV390 | `uiDualScreen.c:150-157`, README "Row watch" | exp | both | no | Peek every 1.5 s after 3 s quiet; "switch" vs "stay" | Scan engine with two entries; second VFO in UI state | 2 KB / 0.2 KB / low | no | med (DMR sync time) |
| Second VFO (A/B) | TA8 | README v2.0.2 "VFO A and VFO B each keep their own mode" | works | both | no | Per-VFO mode | `channel_t vfoB` stored after the settings block (append) | 1 KB / 64 B / – | no | low |
| Band scope / spectrum | PH, TW, RT3S | PH README; TW `uiSpectrum.c`; RT3S README "VFO band scope" | works (TW, RT3S); PH sweep is dev-only host call (`spectrum.c:1-17`) | both | no | Retune + RSSI read per bin; bounded busy time; peak hold, strongest marker, re-centre | Screen that sweeps N bins around the VFO with AT1846S retune and RSSI, in the rtx thread as an OpMode `SCOPE` | 4 KB / 0.5 KB (bins on heap) / med | no | med |
| Waterfall under the scope | TW | README "Spectrum and waterfall" | works | both | no | Colour history | Optional rows on the framebuffer | 1 KB / 0 / low | no | low |
| Fox hunt (RSSI tone, max hold, GPS of max) | RT3S | README "Fox-hunt mode" | works | both | no | Beep pitch from RSSI, max-hold | RSSI screen with pitch beep; GPS fix of maximum if GPS | 1.5 KB / 32 B / – | no | low |
| TX statistics (power, voltage, temperature) | PH, TW | PH README "TA2TWC screens" | works | both | no | What to show during TX | TX screen line with V, set power, TX time | 0.5 KB / – / – | no | low |
| Files in SPI flash: text, voice recorder (rec/play/TX) | user idea; none of the references | – | – | both | no (inbox is a fixed region) | – | File system on the NVM API; Codec2 / AMBE frames stored as received; [specs/flash-files.md](specs/flash-files.md) | 15 KB / 2 KB / low | no | med (flash layout, library choice) |
| Event log / Last heard in flash | RT3S, DB2OE | RT3S README "Event log"; DB2OE "Last Heard log" | works / exp | both | no (inbox only) | Fields, flash wear | Ring in SPI flash next to the inbox, after the flash-layout question is settled | 3 KB / 0.3 KB / – | no | med (flash layout) |
| GPX track log | RT3S | README "GPS track log to GPX" | works | G models | no | – | Points in SPI flash ring; host link exports GPX | 2 KB / 0.2 KB / – | no | low |
| APRS RX on stock radios | RT3S | `aprsRx.c:5`, `i2s.c:133-184` | works | both | mod only (`CONFIG_DATA_RX`) | FM audio on I2S3 at 8 kHz | `stm32_i2s` input as `SOURCE_RTX` on stock builds; reuse our AFSK demodulator | 1 KB / I2S buffers 1 KB / med | **no** | med |
| RTTY, POCSAG, CW, DTMF RX on stock radios | RT3S (DTMF/CW) | README "DTMF and CW decoders" | works | both | mod only | as above | as above, per mode | ≈ 0 / – / – | no | med |
| SSTV RX | RT3S | `sstvRx.h:2-10` (Robot 36/72, Martin, Scottie, PD) | works | both | TX Martin M1 only | 8 kHz FM audio suffices; VIS detection; re-time on sync | Own decoder in `protocols/SSTV`, Martin M1 and Robot 36 first, scaled to 160 × 128 | 6 KB / 8 KB heap / high | no | med |
| HR_C6000 symbol TX (4FSK from the chip) | RF, DB2OE | RF `modem-hrc6000.md` 10.3; DB2OE `C6000_symbols.h` | works (RF, DB2OE one radio) | both | no | Slot timing, deviation scaling | `C6000Symbols` audio output driver behind `CONFIG_HRC6000_SYMBOLS` | 2 KB / 0.6 KB / low | no | med |
| HR_C6000 FM copy RX (baseband without the mod) | RF | `modem-hrc6000.md` 10.6; `hardware-mduv380.md` 3.1 | works (Plus 10 W, P25/NXDN) | 10 W measured | no | 8 kHz, 0-2.75 kHz flat, chip stays in FM | `C6000FmCopy` audio input driver behind `CONFIG_HRC6000_FMCOPY` | 2 KB / 1 KB / low | no | med |
| M17 on stock radios (chip modem TX + FM copy RX + I2S mic) | DB2OE, RF | DB2OE README M17; RF 10.3/10.6 | exp | both | mod only | Measured EVM; calibration ≥ 204 issue | M17 OpMode on the two drivers above; mic over I2S as DMR does today | 0.5 KB / – / – | no | high |
| YSF on stock radios | RF | `ysf-air.md`, modem 10.3 (C4FM target /0.946) | works (RF) | both | mod only (`CONFIG_YSF`) | C4FM deviation correction | YSF OpMode on the drivers above | 0.5 KB / – / – | no | high |
| M17 destinations, link/unlink/ECHO/INFO | DB2OE | README M17 "Destinations" | exp | both | no | Reflector commands in the M17 destination | Destination list in settings (append), ui | 3 KB / 0.3 KB / – | mod (or stock above) | low |
| M17 BERT | DB2OE | README M17 "BERT" | works | both | no | Spec BERT pattern | protocols/M17 BERT frames + test page | 2 KB / – / – | as M17 | low |
| M17 late entry from LICH | DB2OE | README test status "late entry" | works | both | partial (upstream) | Rebuild LSF from LICH | Check upstream code first | 1 KB / – / – | as M17 | low |
| Repeater shift, band plan | DB2OE | README FM "Repeater shift" | works | both | no | IARU regions | Shift + offset in VFO entry; band plan table | 1.5 KB / – / – | no | low |
| 1750 Hz burst on a key | DB2OE | README FM | exp | both | yes (`toneEn`, hash key) | – | – | 0 | no | – |
| 5-tone selcall | TA8, UV390 | TA8 README "5-Tone"; UV390 `fiveTone.c` | works | both | no | Standards ZVEI/CCIR | Tone sequence TX in CW-style OpMode; RX later via I2S | 2 KB / – / – | no | low |
| D-STAR | TA8 (claim), MMDVM | TA8 README modes table; our `MDUV380_MODE_PLAN.md` 1 | claim (no source) | both | planned | – | As MODE_PLAN 1, on the chip modem (GMSK is not 4FSK: **TX via chip not possible**, analog path, mod only) | 25 KB / 20 KB heap / high | **yes** | high |
| P25 phase 1 | RF | `docs/spec/p25.md`; `hardware-mduv380.md` 3.1 | works (RF) | both | no | FM copy RX, IMBE | Needs an IMBE decoder: mbelib-neo (GPL-2.0+, library) — **ask user** | 30 KB / 15 KB / high | no | high |
| NXDN | RF | `docs/spec/nxdn.md`; modem 10.5 | works (RF) | both | no | 2400 sym/s TX via chip, RX via FM copy | AMBE+2 already here (`lib/openambe`) | 15 KB / 5 KB / high | no | high |
| DMRA AES-256 voice | AES | README "What it adds", "Status" | works | 10 W | no | OFB on AMBE parameters, MI via LFSR and Late-Entry | Optional `CONFIG_DMR_AES256`, off by default; key over host link | 6 KB / 0.5 KB / low | no | high (legal) |
| DMR SMS | UV390, RT3S | UV390 README (not interoperable); RT3S `dmrSms.c` | exp | both | **yes** (5 formats) | Interop pitfalls | – | – | no | – |
| Satellites / Doppler | RT3S, OpenGD77 | RT3S `satellite.c` (from OpenGD77) | works | both | no | TLE propagation, Doppler steps | Later; large | 15 KB / 2 KB / med | no | med |
| Home screens, analog S-meter, themes | TW, PH | TW README; PH `uiAnalogMeter.c` | works | both | no | Layout ideas | Optional large-frequency layout | 4 KB / – / – | no | low |
| Languages | TA8, PH | README | works | both | EN/ES only | – | Not planned | – | – | – |
| Web flasher, phone link | TA8 | README "Link" | works | both | no | – | Out of scope (host tools) | – | – | – |
| True dual receive | – | UV390 README:23-24 | impossible | – | – | Single AT1846S | Rejected | – | – | – |
| P25 phase 2 | – | RF modem 10.1 ("TDMA … none") | impossible | – | – | – | Rejected | – | – | – |

## 2. Comparisons and choices

- **Spectrum.** PH's sweep is a host-called measurement in a critical
  section (`spectrum.c:1-17`), so it is a dev tool, not a radio screen. TW
  and RT3S draw a scope on the radio; RT3S adds peak hold, a strongest-signal
  marker and re-centre (README "VFO band scope"). **Choice:** an on-radio
  scope with RT3S's user behaviour, swept from the rtx thread (no critical
  section, no UI-thread radio calls), TW's waterfall as an option.
- **Dual watch.** TA8 (A/B, FM and DMR only), PH (two lines), UV390 (row
  watch with quiet-time and peek interval, "switch"/"stay"). **Choice:**
  UV390's behaviour, because it states the timing that avoids cutting a
  conversation; built on our scan engine.
- **Messages.** We already have five DMR formats, M17, APRS, RTTY, POCSAG,
  CW/Hell/DTMF transports and a flash inbox. UV390's DMR SMS is not
  interoperable (its README); DB2OE adds templates, channel-busy wait and
  forward. **Choice:** keep ours; add DB2OE's channel-busy wait and
  templates.
- **APRS.** Ours: TX, RX on the mod. RT3S: RX on stock radios through I2S.
  **Choice:** RT3S's signal path for stock radios, our decoder.
- **M17.** Ours: upstream path on the mod. DB2OE: chip modem TX, chip mic,
  destinations, BERT. RF: FM copy RX on the Plus 10 W. **Choice:** chip
  modem TX and FM copy RX as separate drivers, so M17 and YSF work on stock
  radios; DB2OE's destinations and BERT afterwards.
- **Scan.** All three do it; DB2OE's (channels, banks, VFO band, `*` to
  start) fits OpenRTX's UI. **Choice:** DB2OE's behaviour, our engine.

## 3. Feasibility

### Resources (measured base, budgets are estimates)

Free today on `openrtx_mduv3x0p_mod` (`scripts/size_report.py`): flash
434 292 B, CCM 31 944 B, heap 89 600 B before thread stacks (peak heap not
measured yet: `rtxctl.py memory` on the radio). Budgets per milestone are in the plan; a milestone that exceeds its
budget by more than 25 % stops for review.

### Conflicts

- **HR_C6000 modes are exclusive:** FM, DMR (slot engine), physical layer
  TX, FM copy RX. Scope, scan and dual watch must close a session before
  retuning into DMR, and DMR in dual watch needs time to sync (one
  superframe, 360 ms, **estimate**).
- **AT1846S state after a mode change:** each mode writes its own set; FM
  must restore everything (bug fixed in `9efeb5e3`; 0x05/0x0F open).
- **I2S3:** stock mic, DMR vocoder PCM and the stock RX tap share it: one
  owner at a time, through `audio_path` priorities.
- **Single receiver:** scan, dual watch and scope all retune the one
  receiver; only one runs at a time.
- **Timers/DMA:** TIM5 (OOK/CW pulses), TIM3 CH3 (modulator PWM), ADC2 DMA
  (mod RX), SPI DMA (display): a scope must not retune during a TX.
- **SPI flash:** our inbox at 0xF00000 vs the TYT user-ID database (open);
  inbox, event log, GPX, last heard and recordings share one reserved,
  documented region through the file system (M11).
- **Codeplug:** TYT format read/write (`cps_io_native_MDUV3x0.c`); DCS now
  round-trips; new per-channel fields (scan skip) map to TYT bits where they
  exist, else to an OpenRTX side table.
- **Keys:** macro menu 1-9 are all used (`MDUV380_MENU_TREE.md`); scan,
  A/B and scope need new bindings (`*` long, `#` long, SK2 combos):
  **open question**.
- **Settings:** each new field appended to `settings_t`; the flash save
  stalls the CPU (review finding) and must not run during RX.

### Stock radio versus mod

| Mode | Stock RX path | Stock TX path | Mod |
|---|---|---|---|
| FM | AT1846S → HR_C6000 → speaker | mic → HR_C6000 | – |
| DMR, DMR2 | HR_C6000 slot engine | HR_C6000, mic over I2S | – |
| APRS, RTTY, POCSAG, CW, DTMF, SSTV RX | I2S3 tap, 8 kHz (verify) | PWM → HR_C6000 line in (as today) | improves RX (flat path) |
| M17, YSF | FM copy (verify) | HR_C6000 symbol TX, mic over I2S | today's path |
| NXDN, P25 | FM copy | symbol TX | – |
| D-STAR (GMSK) | FM copy band 0-2.75 kHz is enough for 4800 bit/s GMSK (unverified) | not by the chip (4FSK only): PWM line in | TX path today |
| OOK, CW carrier | – | carrier keying | – |
