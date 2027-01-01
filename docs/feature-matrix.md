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

This was the planning document. The columns "In our base" (section 1) and
"Notes" (section 4) say what is built, checked against the code on
2026-12-31. The costs and the comparisons are those of the plan. How to use
what is built is in [guide/](guide/README.md); what was tried on a radio is in
[guide/limits.md](guide/limits.md), feature by feature in
[guide/features.md](guide/features.md).

## 1. Inventory

| Feature | Best source | Evidence | Status there | 5/10 | In our base | What we learn | Our approach | Flash / RAM / CPU (est.) | Mod | Risk |
|---|---|---|---|---|---|---|---|---|---|---|
| Full backup and restore incl. calibration and SPI flash | DB2OE (qRTX) | DB2OE `README.md` "With a PC (USB)" | works | both | yes: [spec](specs/backup-restore.md) | Back up calibration and the TYT codeplug before any flash; restore on a version downgrade | Host-link commands to read SPI flash and security registers; `rtxctl.py backup/restore` | 3 KB / 0.5 KB / – | no | low |
| Build and size report | ours | `arm-miosix-eabi-size -A` | – | both | yes: [spec](specs/size-report.md) | – | `scripts/size_report.py` comparing against a stored baseline per target | 0 | no | low |
| RSSI in dBm, calibrated per band; squelch in dBm | DB2OE | `README.md` "Radio, display and operation" | works (one radio) | both | yes: [spec](specs/rssi-squelch-dbm.md) | Per-band offset table; squelch set on the same scale as the meter | Calibration offset per band in settings (appended); squelch level → dBm; host-link readout | 1 KB / 8 B / – | no | low |
| DCS (CDCSS) encode/decode | RF | `drivers/rf/at1846s/at1846s.c:369-467`, `subaudio.c` | works (RF boards) | both | yes: [spec](specs/dcs.md); not tried with a signal | Register use, bit reversal | Done; **needs clean-room review** (written while reading RF code) and radio test | 1.3 KB measured / 0 / – | no | med |
| CTCSS/DCS tail elimination | DB2OE, RF | DB2OE `README.md` FM; RF `at1846s.c` `at1846s_tx_tail()` | exp | both | yes, without phase reversal: [spec](specs/tone-tail.md); not tried on the air | Phase reversal / turn-off code at TX end | OpMode_FM sends 120°/180° reversal or DCS turn-off for ≈ 200 ms before PA off | 0.5 KB / – / – | no | low |
| Channel / bank / VFO scan | DB2OE, RF, TA8 | DB2OE README "Scan"; RF `core/radio/radio_sm.c` | works | both | yes: [spec](specs/scan.md) | Stop on squelch, resume timers, skip | UI-thread scan engine stepping `state.channel` through `sync_rtx` | 3 KB / 0.3 KB / low | no | low |
| Dual watch (A/B), fast switching | UV390 | `uiDualScreen.c:150-157`, README "Row watch" | exp | both | yes: [spec](specs/dual-watch.md) | Peek every 1.5 s after 3 s quiet; "switch" vs "stay" | Scan engine with two entries; second VFO in UI state | 2 KB / 0.2 KB / low | no | med (DMR sync time) |
| Second VFO (A/B) | TA8 | README v2.0.2 "VFO A and VFO B each keep their own mode" | works | both | yes: [spec](specs/dual-watch.md) | Per-VFO mode | `channel_t vfoB` stored after the settings block (append) | 1 KB / 64 B / – | no | low |
| Band scope / spectrum | PH, TW, RT3S | PH README; TW `uiSpectrum.c`; RT3S README "VFO band scope" | works (TW, RT3S); PH sweep is dev-only host call (`spectrum.c:1-17`) | both | yes: [spec](specs/band-scope.md) | Retune + RSSI read per bin; bounded busy time; peak hold, strongest marker, re-centre | Screen that sweeps N bins around the VFO with AT1846S retune and RSSI, in the rtx thread as an OpMode `SCOPE` | 4 KB / 0.5 KB (bins on heap) / med | no | med |
| Waterfall under the scope | TW | README "Spectrum and waterfall" | works | both | yes: [spec](specs/band-scope.md) | Colour history | Optional rows on the framebuffer | 1 KB / 0 / low | no | low |
| Fox hunt (RSSI tone, max hold, GPS of max) | RT3S | README "Fox-hunt mode" | works | both | yes: [spec](specs/fox-hunt.md) | Beep pitch from RSSI, max-hold | RSSI screen with pitch beep; GPS fix of maximum if GPS | 1.5 KB / 32 B / – | no | low |
| TX statistics (power, voltage, temperature) | PH, TW | PH README "TA2TWC screens" | works | both | yes, without temperature: [spec](specs/tx-status.md) | What to show during TX | TX screen line with V, set power, TX time | 0.5 KB / – / – | no | low |
| Files in SPI flash: text, voice recorder (rec/play/TX) | user idea; none of the references | – | – | both | yes: [spec](specs/flash-files.md), [recorder](specs/voice-recorder.md) | – | File system on the NVM API; Codec2 / AMBE frames stored as received; [specs/flash-files.md](specs/flash-files.md) | 15 KB / 2 KB / low | no | med (flash layout, library choice) |
| Event log / Last heard in flash | RT3S, DB2OE | RT3S README "Event log"; DB2OE "Last Heard log" | works / exp | both | yes: [spec](specs/event-log.md) | Fields, flash wear | Ring in SPI flash next to the inbox, after the flash-layout question is settled | 3 KB / 0.3 KB / – | no | med (flash layout) |
| GPX track log | RT3S | README "GPS track log to GPX" | works | G models | yes, files in `/gpx` | – | Points in SPI flash ring; host link exports GPX | 2 KB / 0.2 KB / – | no | low |
| APRS RX on stock radios | RT3S | `aprsRx.c:5`, `i2s.c:133-184` | works | both | yes: [spec](specs/stock-rx-tap.md); not tried on a stock radio | FM audio on I2S3 at 8 kHz | `stm32_i2s` input as `SOURCE_RTX` on stock builds; reuse our AFSK demodulator | 1 KB / I2S buffers 1 KB / med | **no** | med |
| RTTY, POCSAG, CW, DTMF RX on stock radios | RT3S (DTMF/CW) | README "DTMF and CW decoders" | works | both | RTTY and POCSAG: as APRS; no CW or DTMF decoder | as above | as above, per mode | ≈ 0 / – / – | no | med |
| SSTV RX | RT3S | `sstvRx.h:2-10` (Robot 36/72, Martin, Scottie, PD) | works | both | yes: [spec](specs/sstv-rx.md); not tried on the air | 8 kHz FM audio suffices; VIS detection; re-time on sync | Own decoder in `protocols/SSTV`, Martin M1 and Robot 36 first, scaled to 160 × 128 | 6 KB / 8 KB heap / high | no | med |
| HR_C6000 symbol TX (4FSK from the chip) | RF, DB2OE | RF `modem-hrc6000.md` 10.3; DB2OE `C6000_symbols.h` | works (RF, DB2OE one radio) | both | code behind flags that are off: [spec](specs/hrc6000-symbol-tx.md) | Slot timing, deviation scaling | `C6000Symbols` audio output driver behind `CONFIG_HRC6000_SYMBOLS` | 2 KB / 0.6 KB / low | no | med |
| HR_C6000 FM copy RX (baseband without the mod) | RF | `modem-hrc6000.md` 10.6; `hardware-mduv380.md` 3.1 | works (Plus 10 W, P25/NXDN) | 10 W measured | code behind flags that are off: [spec](specs/hrc6000-fm-copy.md) | 8 kHz, 0-2.75 kHz flat, chip stays in FM | `C6000FmCopy` audio input driver behind `CONFIG_HRC6000_FMCOPY` | 2 KB / 1 KB / low | no | med |
| M17 on stock radios (chip modem TX + FM copy RX + I2S mic) | DB2OE, RF | DB2OE README M17; RF 10.3/10.6 | exp | both | code behind `CONFIG_M17_CHIP`, off: [spec](specs/digital-on-stock.md) | Measured EVM; calibration ≥ 204 issue | M17 OpMode on the two drivers above; mic over I2S as DMR does today | 0.5 KB / – / – | no | high |
| YSF on stock radios | RF | `ysf-air.md`, modem 10.3 (C4FM target /0.946) | works (RF) | both | code behind `CONFIG_YSF_CHIP`, off: [spec](specs/digital-on-stock.md) | C4FM deviation correction | YSF OpMode on the drivers above | 0.5 KB / – / – | no | high |
| M17 destinations, link/unlink/ECHO/INFO | DB2OE | README M17 "Destinations" | exp | both | yes: [spec](specs/m17-extras.md) | Reflector commands in the M17 destination | Destination list in settings (append), ui | 3 KB / 0.3 KB / – | mod (or stock above) | low |
| M17 BERT | DB2OE | README M17 "BERT" | works | both | yes: [spec](specs/m17-extras.md) | Spec BERT pattern | protocols/M17 BERT frames + test page | 2 KB / – / – | as M17 | low |
| M17 late entry from LICH | DB2OE | README test status "late entry" | works | both | partial (upstream) | Rebuild LSF from LICH | Check upstream code first | 1 KB / – / – | as M17 | low |
| Repeater shift, band plan | DB2OE | README FM "Repeater shift" | works | both | yes: [spec](specs/repeater-shift.md) | IARU regions | Shift + offset in VFO entry; band plan table | 1.5 KB / – / – | no | low |
| 1750 Hz burst on a key | DB2OE | README FM | exp | both | yes (`toneEn`, hash key) | – | – | 0 | no | – |
| 5-tone selcall | TA8, UV390 | TA8 README "5-Tone"; UV390 `fiveTone.c` | works | both | yes: [spec](specs/selcall.md); not tried with another radio | Standards ZVEI/CCIR | Tone sequence TX in CW-style OpMode; RX later via I2S | 2 KB / – / – | no | low |
| D-STAR | TA8 (claim), MMDVM | TA8 README modes table; our `MDUV380_MODE_PLAN.md` 1 | claim (no source) | both | voice both ways, mod only: [dstar.md](specs/dstar.md), not tried on the air | – | As MODE_PLAN 1, on the chip modem (GMSK is not 4FSK: **TX via chip not possible**, analog path, mod only) | 25 KB / 20 KB heap / high | **yes** | high |
| P25 phase 1 | RF | `docs/spec/p25.md`; `hardware-mduv380.md` 3.1 | works (RF) | both | who calls, no voice, mod only: [p25.md](specs/p25.md), not tried on the air | FM copy RX, IMBE | Needs an IMBE decoder: mbelib-neo (GPL-2.0+, library) — **ask user** | 30 KB / 15 KB / high | no | high |
| NXDN | RF | `docs/spec/nxdn.md`; modem 10.5 | works (RF) | both | voice both ways, mod only: [nxdn.md](specs/nxdn.md), not tried on the air | 2400 sym/s TX via chip, RX via FM copy | AMBE+2 already here (`lib/openambe`) | 15 KB / 5 KB / high | no | high |
| DMRA AES-256 voice | AES | README "What it adds", "Status" | works | 10 W | no, spec only: [aes256.md](specs/aes256.md) | OFB on AMBE parameters, MI via LFSR and Late-Entry | Optional `CONFIG_DMR_AES256`, off by default; key over host link | 6 KB / 0.5 KB / low | no | high (legal) |
| DMR SMS | UV390, RT3S | UV390 README (not interoperable); RT3S `dmrSms.c` | exp | both | **yes** (5 formats) | Interop pitfalls | – | – | no | – |
| Satellites / Doppler | RT3S, OpenGD77 | RT3S `satellite.c` (from OpenGD77) | works | both | yes: [spec](specs/satellites.md); not tried with a satellite | TLE propagation, Doppler steps | Later; large | 15 KB / 2 KB / med | no | med |
| Home screens, analog S-meter, themes | TW, PH | TW README; PH `uiAnalogMeter.c` | works | both | home screens and themes: [spec](specs/home-screen.md); no analog meter | Layout ideas | Optional large-frequency layout | 4 KB / – / – | no | low |
| Languages | TA8, PH | README | works | both | EN/ES only | – | Not planned | – | – | – |
| Web flasher, phone link | TA8 | README "Link" | works | both | no | – | Out of scope (host tools) | – | – | – |
| True dual receive | – | UV390 README:23-24 | impossible | – | – | Single AT1846S | Rejected | – | – | – |
| P25 phase 2 | RF | RF feature list `P25_PHASE2` (2026-12-25): soft modem RX of a two-slot carrier, voice through the DMR vocoder; older RF modem 10.1 said "TDMA … none" | claim | both | no | RX from the FM copy path, AMBE+2 half rate | RX only, after P25 trunking; low priority (section 5) | large | no | high |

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

What is free now: [memory-use.md](memory-use.md). At the start of the plan,
on `openrtx_mduv3x0p_mod` (`scripts/size_report.py`): flash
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
- **Keys:** settled: `*` starts the scan, MONI + `*` changes the side,
  MONI + `#` is dual watch, MONI + 0 the repeater shift; F1 can be assigned.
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

## 4. Survey of 2026-12-25: what we still lack

Asked by the user on 2026-12-25: every reference project read again for
features this firmware does not have yet. Read from the READMEs and
feature lists (behaviour only, no code). Besides the repos above:
**K5** the UV-K5 firmwares (`uv-k5-firmware-custom` F4HWN/egzumer,
`uv-k5-firmware-aprs`, `uvk5cec`, `uv-k5-pocsag`), **MDC**
`fsync-mdc1200-decode`, **INV** `deinvert`, **MC** MeshCore, **BR**
Bruce, **PG** the user's own `pager` project (`docs/PROTOCOLS.md`,
`SCRIPTING.md`). Features already built or already planned (items 4-8,
themes, games) are left out. Fit: **yes** on this hardware, **mod**
needs the M17 mod (audio through the MCU), **no** with the reason.

### FM and signalling

| Feature | Seen in | Fit | Notes, cost (est.) |
|---|---|---|---|
| CTCSS/DCS tone search: find the tone of a received signal | K5, RF (`SUBTONE` tone scan) | yes | built: CTCSS (`fm-signalling`) and DCS both polarities (`dcs-search`, docs/specs/dcs-search.md), AT1846S detector stepping; 2 KB |
| Roger beep / end-of-transmission tone (FM, selectable) | RF, K5 (EOT alert) | yes | built (`roger-beep`, docs/specs/roger-beep.md): 5 patterns, AT1846S tone generator; 0.5 KB |
| 5-tone selcall (ZVEI, CCIR, EEA) encode and decode | TA8, UV390 (already listed in section 1) | yes | send built (`selcall`, docs/specs/selcall.md): ZVEI1/CCIR/EEA ID at PTT press or release; decode shows callers; 3 KB |
| MDC1200 and FleetSync PTT ID: send our ID, show the caller's | MDC | yes (decode: RX tap) | receiving built (docs/specs/msk-id.md): ID on the screen and in Last heard; sending MDC1200 built, FleetSync not |
| Voice inversion scrambler/descrambler, simple and split band | INV | mod | audio through the MCU in FM; carrier presets; not encryption; 3 KB |
| VOX delay, squelch tail tones and CTCSS reverse-phase tail | K5 | yes | built: VOX hang time and tone tail, with the phase turned by 120 or 180 degrees |
| PTT one-push (toggle) | K5 | yes | built: Settings > Radio > TX & shift > PTT toggle |
| TX time-out and end alerts (sound, screen) | K5 | yes | built: TX Timer, Timer ends TX, Timer alert |
| 6.25 kHz narrow FM | K5 | check | AT1846S bandwidth registers; verify on radio |
| Receive-only band edges (TA8: 360-380 MHz RX) | TA8 | check | AT1846S range beyond the bands; RX only, verify on radio |

### Digital and data

| Feature | Seen in | Fit | Notes, cost (est.) |
|---|---|---|---|
| DMR talker alias (send ours, show theirs) | RF | yes | built ([spec](specs/dmr-extras.md)); not tried on the air |
| DMR call alert, radio check, emergency alarm and call | RF | yes | built ([spec](specs/dmr-extras.md)); not tried on the air |
| DMR colour code scan and "finder" (any CC, both slots, private calls) | TA8 | yes | built: CC finder ([spec](specs/dmr-extras.md)); no monitor screen |
| DMR repeater roaming by position | RF | yes (GPS) | built by signal strength, not by position ([spec](specs/dmr-roaming.md)); not tried with real ones |
| Automatic "ALL" mode: hear any mode on one frequency, answer in it | TA8 (planned) | yes | mode detection by sync, cycling the OpModes; large, needs care with timing |
| Mic gain per digital mode | TA8 | yes | built for FM and DMR |
| APRS digipeater and iGate-less KISS TNC over USB | RF, MC (KISS modem) | yes | built ([spec](specs/kiss-tnc.md)), over the host link or the serial port |
| APRS stations list with distance, radar view, messages auto-ack | RT3S | yes | built: station list, also Mic-E ([spec](specs/aprs-mice.md)); radar view ([spec](specs/radar.md)); acknowledgements ([spec](specs/aprs-auto.md)) |
| 406 MHz distress beacons (Cospas-Sarsat, first generation) | | mod | built ([spec](specs/beacon-406.md)); not tried on the air |
| Weather balloons: radiosondes RS41 and DFM | | mod | built ([spec](specs/radiosonde.md)); not tried on the air |
| FLEX pagers, all four modes, receive | | mod | built ([spec](specs/flex.md)); not tried on the air |
| Ships: DSC and ATIS in FM | | yes | built ([spec](specs/marine.md)); not tried on the air |
| Weather alerts of NOAA stations (SAME) in FM | | yes | built ([spec](specs/weather-alerts.md)); not tried on the air |
| Global APRS beacon on its own TX frequency | TA8, RT3S | yes | beacons built on the channel in use ([spec](specs/aprs-auto.md)); own frequency not built |
| Multi-hop text messaging (mesh) over our data modes | K5-aprs (NUNU), MC | yes | built over M17 texts only ([spec](specs/mesh-messaging.md)); not tried on the air |
| Messenger encryption (ChaCha20) | K5-aprs | yes | built with AES-256, off by default ([spec](specs/message-encryption.md)) |
| MMDVM hotspot mode over USB (radio as a simplex hotspot) | RF | System Fusion and D-STAR built, not tried: [mmdvm.md](specs/mmdvm.md) | DMR not possible: the chip gives no raw bursts |
| Scripting: text files of host-link commands with DELAY/LOOP/IF | PG | yes | built, on the radio and on the PC ([spec](specs/automation.md)) |
| Weather sensors and more fixed-code OOK protocols | PG | mod | built ([spec](specs/ook-rx.md)); an EV1527 code read on the air, sensors not tried |
| OOK record and replay (raw pulse timings to a file) | PG, BR | mod | recording to the PC built ([spec](specs/ook-rx.md)); known codes are sent from a preset, no raw replay |

### Field, GPS and scanning

| Feature | Seen in | Fit | Notes, cost (est.) |
|---|---|---|---|
| GPX track log | RT3S (section 1) | yes | built: files in `/gpx` |
| Waypoints: mark, name, navigate with arrow and distance | RT3S | yes (GPS) | built: `/gps/waypoints.csv`, up to 64 |
| MGRS/UTM position, trip computer (distance, speeds, climb) | RT3S | yes (GPS) | built: position formats and trip screen |
| Coverage survey: signal level with GPS position, logged | RT3S | yes (GPS) | built: Signal log, `/signal/YYYYMMDD.csv` |
| Radio check screen: each over's length, average and peak level | RT3S | yes | not built; length and level of an over are in the event log ([spec](specs/event-log.md)) |
| EMCOM tools: PACE channel plan, schedules, net control list | RT3S | yes | built ([spec](specs/emcom.md)) |
| Satellites with Doppler | RT3S (section 1) | yes | built: [spec](specs/satellites.md) |
| Scope: peak hold, strongest marker, re-centre the VFO on it, band presets | RT3S, K5 | yes | built ([spec](specs/band-scope.md)) |
| Scope stops and plays the captured signal | PH | yes | built: Auto listen ([spec](specs/band-scope.md)) |
| Scan lists, temporary channel exclusion, squelch and step on keys | K5 | yes | built ([spec](specs/scan.md)) |
| Frequency offset for an up/down converter | K5-aprs | yes | built ([spec](specs/converter.md)) |

### Screen and use

| Feature | Seen in | Fit | Notes, cost (est.) |
|---|---|---|---|
| High-contrast and monochrome screen styles (colour-blind, low vision) | RT3S | yes | built: themes and single colours in Settings > Display |
| Large home screen, signal history, Q %, TX screen with time-out bar and mic level | TW, PH | yes | large home screen built ([spec](specs/home-screen.md)) |
| Volume and squelch bar, volume lock | PH, RT3S | yes | volume lock built |
| Key lock (keys, or keys and PTT), auto lock after a delay | K5 | yes | built ([spec](specs/key-lock.md)) |
| Power-on PIN and safe power-on (hold a key) | K5, TA8 | yes | PIN built ([spec](specs/pin-lock.md)); a key held at power-on only keeps scripts from starting; a time without automatic TX: [spec](specs/comfort.md) |
| Auto power-off after idle | K5 | check | built ([spec](specs/comfort.md)); whether the latch cuts the supply with the knob on is not verified |
| Blackout: screen and LEDs off, silent | RT3S | yes | built ([spec](specs/blackout.md)) |
| Canned messages | UV390 | yes | built: `/msg/quick.txt` |
| Boot screen with callsign | TW | yes | built ([spec](specs/home-screen.md)) |
| QR code of our callsign/contact on the screen | BR | yes | built ([spec](specs/comfort.md)) |
| Audio spectrum (FFT) of RX or the mic | BR | yes | built for RX in FM ([spec](specs/comfort.md)) |
| Battery voltage calibration from the menu | K5 | yes | built: Settings > Display > Battery trim |
| Crash log and watchdog | RF | yes | built ([spec](specs/diagnostics.md)): read by `rtxctl.py crash` and in Tools > Diagnostics |
| Remote control from a phone through a PC (screen, audio, PTT) | TA8 (Link) | yes (host side) | the PC part is built ([spec](specs/companion-app.md)); nothing for phones |

### Not possible on this hardware

Broadcast FM and air-band AM receive, SSB (the AT1846S has no such
demodulator or range); Wi-Fi, BLE, NFC and IR tools (no such chips);
flashlight. Jammers are illegal and not
considered.

### Proposed for the plan

Grouped into branches, after items 4-8 and before themes and games:
**13 fm-signalling** (tone search, roger beep, VOX delay, PTT toggle,
TOT alerts, 5-tone, MDC1200/FleetSync), **14 dmr-extras** (talker alias,
call alert, radio check, emergency, CC scan/finder, mic gain per mode),
**15 aprs-tnc** (KISS TNC over USB, digipeater, station list, beacon
QSY), **16 field-tools** (waypoints, MGRS, trip, coverage, radio check,
GPX to a file), **17 scope-scan-extras**, **18 ui-safety** (key lock,
PIN, blackout, volume lock, canned messages, battery calibration, crash
log), **19 scripting**, **20 mesh-messaging**, later: ALL mode, MMDVM
hotspot, scrambler, QR, audio FFT, satellites.

## 5. RadioFoundry feature list for this radio (2026-12-25)

The user pasted RadioFoundry's build options for the MD-UV380/390
(feature names and one-line descriptions only, no code read). Checked
against `mduv3x0p`. Already built: FM, CTCSS/DCS, DMR voice, VFO A/B,
scan, dual watch, beeps, DTMF TX, VOX, 1750 Hz, GPS, YSF, DMR SMS/LRRP,
APRS, DMR ID database (`userdb.h`), task stacks, USB and host link.
Already planned: tone chains and roger beep (13), emergency, roaming,
GPS in the embedded LC (14), KISS TNC (15), sky plot (16), nuisance
delete (17), crash log and screen (18), channel/zone/contact editors
(7), colour themes (11), MMDVM hotspot and satellites (later), RX past
the bands (section 4, "check").

### New candidates

Built since: frequency trim ([spec](specs/freq-trim.md)), actions for F1, the parrot
([spec](specs/parrot.md)), the bootloader from the host link
([spec](specs/dfu-entry.md)), the diagnostics page ([spec](specs/diagnostics.md)),
zones as files ([spec](specs/file-transfer.md)) and IP over DMR
([spec](specs/ip-over-dmr.md)). Not built: NXDN, the filters for soft-modem RX, the
qdmr protocol. The table is that of the survey.

| Feature (RF name) | Fit | Notes, cost (est.) | Plan |
|---|---|---|---|
| Frequency trim in Settings > Advanced (`REF_TRIM`) | yes | TCXO offset next to the calibration; DMR and 4FSK modes are sensitive to it; 0.5 KB | 18 |
| Key assignment (`KEY_ASSIGN`) | yes | answers the open key question (section 3, Keys) for scan, A/B, scope; 2 KB | before 13 |
| Single frequency (parrot) repeater (`SFR`) | yes | on top of the voice recorder: record an over, send it back; unattended TX: your approval and local rules; 2 KB. The one that repeats in the other DMR slot is not possible: [dmr-sfr.md](specs/dmr-sfr.md) | after 4 |
| NXDN and its 15-bit scrambler (`NXDN`, `NXDN_SCRAMBLER`) | yes | section 1 row; AMBE+2 is here; scrambler is small | later |
| CTCSS notch, DCS remover, equalizer for soft-modem RX (`AIR_RX_ADAPT`) | yes | makes the FM copy path usable for M17, YSF, NXDN on stock radios; 2 KB | with the FM copy driver |
| Build hash and chips on About and the host link (`SUPPORT_INFO`) | yes | matches a radio to an image; < 0.5 KB | 18 |
| Reboot into the bootloader from the host link (`STUB_ENTRY`) | check | our own command code (theirs is RF-specific); verify how the TYT bootloader is entered; 0.3 KB | 18 |
| Diagnostics page (`DIAG`) | yes | values the host link already has, on a screen; 1 KB | 18 |
| qdmr open-firmware CPS protocol (`CPS_OPENFW`) | yes | from the protocol description; only if qdmr is wanted next to CSV/MTP; 4 KB | later |
| Send a zone or channel over the air (`ZONE_SHARE`) | yes | as a file of our CSV rows over item 6, not RF's format; small | with 6 |
| IP over DMR (`DMR_IP_GATEWAY`, `USB_NETWORK`, `DMR_UDP_COMPRESS`) | yes | see below | after 6 |

### IP over DMR

The air side exists: `dmr_data` (TS 102 361-1 9.2.6, 500 B packets,
SAP 4 IP), `dmr_udp`, and host link commands to send and report raw
packets (`hostlink.h:142`, `:385`). Throughput in direct mode is one
burst per 60 ms: about 200 B/s at rate 1/2, 300 at 3/4, 400 at rate 1
(computed, not measured); UDP and ping are fine, TCP crawls (each ACK
turns the radio round). Whether BrandMeister routes arbitrary IP data
is unverified: count on radio to radio, simplex or through a repeater.

1. PC script (`scripts/`): a TUN interface, MTU 500, packets over the
   existing host link commands; IP address to DMR ID mapping as a
   setting (Motorola's convention to be checked). No firmware.
2. Confirmed data (block acknowledgements and resends) and rate 3/4
   and rate 1 blocks in `dmr_data`; 3-4 KB.
3. USB network card as a third USB mode next to the serial port and
   MTP, on the same endpoints (`usb_mtp.cpp:42-44`): CDC-NCM (drivers
   built into Windows 10+, Linux, macOS), ARP for the gateway, a small
   DHCP server, Ethernet to DMR bridge; NCM caps datagrams at 500 B.
   About 7 KB flash, 2-3 KB heap allocated only in network mode. The
   serial host link is gone in that mode, so add a small UDP responder
   (ping, host link over UDP, about 2 KB). No TCP on the radio.
4. Compressed UDP/IP headers (SAP 3) for Motorola interop and about
   25 B saved per packet.

Transmits need a TX enable switch and a wait for a free channel.

### Only if wanted

DMR basic privacy (8/16-bit keys) and AES-256 (section 1), NXDN
scrambler: encryption is not allowed on amateur bands in most
countries, so off by default behind a flag. DMR Tier III trunking
(control channel, calls, supplementary data, gateways) and P25 trunked:
large, mostly for listening to commercial systems. P25 phase 1 still
needs IMBE (mbelib licence question). P25 phase 2: RX only, after P25
trunking. More languages and CJK glyphs: RF leaves them out on this
radio; each would need every string table.

### Rejected

**Changed later:** the user asked for a web page, services and a browser after all.
They are built, with a small TCP of our own ([net-services.md](specs/net-services.md),
[net-clients.md](specs/net-clients.md)), and so is rigctld as a PC script
([rigctld.md](specs/rigctld.md)). The rest stays rejected. As decided on 2026-12-25:

Web page, HTTP/JSON, web control, minimal TCP, KISS over TCP, mDNS,
APRS-IS, USRP audio linking, TFTP codeplug and ID database (MTP and the
CSV config cover them): the user decided "no web" on 2026-12-25, and a
TCP stack costs tens of KB plus RAM per socket. rigctld: a PC script
turning rigctld commands into `rtxctl` calls instead, if wanted.
SNMP, PPP, split-duplex repeater, control station: niche, RF leaves
most out too. FOTA: RF has not written it for this radio either, and a
second-stage bootloader can brick it. Anti-aliased fonts: flash size.

## 6. Survey of 2026-12-31: other firmwares for this radio, again

Asked by the user. RadioFoundry and the other firmwares of the MD-380/UV380
series, from their documentation only; "they have it" is what they say, not
checked. The local copies of RadioFoundry (4f755642) and TA8BMO are older
than what is online. What was missing here, most useful first:

| # | Feature | Here |
|---|---|---|
| 1 | Call a DMR talkgroup or ID typed in | done, [specs/dmr-calls.md](specs/dmr-calls.md) |
| 2 | PTT answers the DMR call heard last for some seconds | done, same |
| 3 | Receive battery saver | done, Settings > Security > Battery save; what it saves was not measured |
| 4 | PTT refused on a busy channel | done: DMR as 1, FM in [specs/fm-everyday.md](specs/fm-everyday.md) |
| 5 | Talkaround and reverse on a key | done, MONI+0, same |
| 6 | APRS beacons by time or by movement | built, off by default: [spec](specs/aprs-auto.md); not tried on the air |
| 7 | DTMF from the keypad during TX, stored sequences, decoder | keypad built: [spec](specs/dtmf-keys.md), not tried on the air; sequences and decoder open |
| 8 | DMR roaming between repeaters | built: [spec](specs/dmr-roaming.md); not tried with real ones |
| 9 | Position inside DMR voice calls | built: [spec](specs/dmr-extras.md); not tried on the air |
| 10 | DMR tones: talk, refused, end of call | done, as 1 |
| 11 | Low battery warnings, time left | warnings done, same; time left: [spec](specs/comfort.md) |
| 12 | Fixed position without GPS | built: [spec](specs/position.md); not in beacons |
| 13 | SOS over APRS | built, on F1 after you assign it: [spec](specs/aprs-auto.md); not tried on the air |
| 14 | Even level of DMR voices | built: [spec](specs/dmr-voice-level.md); not heard yet |
| 15 | Browsing YSF rooms | not possible from the published document; DG-ID sent and filtered: [spec](specs/ysf-dgid.md) |
| 16 | Locator, sunrise and sunset, day and night theme | locator and sun: [spec](specs/position.md); theme: [spec](specs/comfort.md) |

What did less than elsewhere is done: delivery status of texts, DMR and APRS
([spec](specs/message-delivery.md)), DMR monitor on F1
([spec](specs/dmr-calls.md)), ISS presets for SSTV with Doppler
([spec](specs/satellites.md)), span presets of the band scope.

Not wanted: remote monitor (opens another radio's microphone unnoticed).

Doubt: one project says the RS41 weather balloon cannot be decoded behind the
8 kHz voice filter. The decoder is built for the modified radio only
([spec](specs/radiosonde.md)) and was not tried with a balloon.
