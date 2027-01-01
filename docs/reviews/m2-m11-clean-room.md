<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Clean-room review: M2 to M11 and settings-candidates

Reviewed 2026-12-24 in a separate session, on branch
`clean-room-review-m2-m11` from `mduv3x0p-features` at `ead6c73c`. The method
and severities are those of [m1-clean-room.md](m1-clean-room.md): **must
rewrite** (copied, ported or translated), **should reword** (close
paraphrase, a distinctive name, or a missing citation), **fine**
(independent, or a shared public source or base).

## Method

References, read as data only (nothing run or built), at the commits listed
in [../references.md](../references.md): RadioFoundry, OpenGD77-TA8BMO,
OpenGD77-AES256, md-uv390-firmware, Phantom-OpenGD77, OpenGD77-TA2TWC,
OpenRTX DB2OE, opengd77-rt3s-experiments, OpenDMR, MMDVM_HS, MMDVM_CM.

1. **Lines.** Every C, C++, Python and linker file added or changed between
   `5f2c3037` and `ead6c73c` (255 files): each line of 22 characters or more
   that is not trivial was looked up in all the references. Lines that were
   already in our tree at `5f2c3037` were left out, so code DB2OE shares with
   upstream OpenRTX does not count.
2. **Token windows.** The same files, comments removed, cut into windows of
   20 tokens, and of 30 tokens with every identifier replaced by a
   placeholder (to catch renamed copies). Windows found in a reference and
   not in our base were counted per reference file, and each pair with a
   count worth a look was reduced to line ranges on both sides and read.
3. **Milestone diffs against DB2OE.** For each merge, the added lines of
   every file DB2OE also has (same path) were compared with DB2OE's version.
4. **Names.** Every identifier of 8 characters or more that is new in our
   tree was looked up in the references; the shared ones (237) were sorted
   into language and library words, standard or spec terms, and names worth
   a look.
5. **Reading.** For each milestone, the new modules were read next to the
   reference code for the same feature, and the specs and hardware facts
   were checked for citations and "verify on radio" marks.

The scripts were throw-away tools in the session scratchpad; they are not
part of the tree.

## Summary

| Milestone | Merge (second parent) | Result |
|---|---|---|
| DCS (before M2, not in the M1 range) | `38ebe9ab`, `d3ca2d08` | 1 must rewrite, 1 should reword: **fixed** |
| M2 review fixes | `1ef5ecfe` (`ceca138c`) | fine |
| M2b messenger fixes | `e5afa72d` (`de0e1254`) | fine |
| M3 signal, DCS tail | `05293a7e` (`151b75e7`) | fine |
| M4 scan | `dd62c8a4` (`4c387539`) | fine |
| M5 dual watch | `8a59ba95` (`1fae7f43`), `b2931acc` | fine |
| M6 scope, fox hunt | `4bd65fdf` (`320503ea`), `ab21092b` (`b79b266f`) | fine |
| M7 stock RX tap | `8d1d7cbb` (`206d7ed1`) | fine |
| M8 HR_C6000 drivers | `d7c8e1cc` (`33cc82dc`) | fine, names recorded |
| M9 digital on stock | `555b0dff` (`cf0ecbd8`), `af9193d8` (`bba546bf`) | fine |
| M10 SSTV receive | `0cf83568` (`f68a934b`), `dbfad516` (`90317e6b`) | 1 should reword: **fixed**; values recorded; 1 citation added |
| M11 littlefs, log, file commands | `55f4fa06` (`cba13181`) | fine |
| M11 mass storage | `cd7d462c` (`82a6f9fe`) | fine |
| fix-settings-storage | `09fb0eb8` (`034d7204`) | fine |
| settings-candidates | `d6883810` (`abb4e3c8`) | fine |

One function was ported (the DCS Golay encoder) and has been rewritten. The
rest of the new code shares nothing with the references beyond generic C,
textbook algorithms, standard terms, names that follow from the RadioFoundry
spec, and code from our own base.

## DCS codes and the AT1846S CDCSS registers (before M2)

Commits `38ebe9ab` "core: add the DCS codes and their Golay words" and
`d3ca2d08` "drivers: MD-UV3x0: send and detect DCS codes" sit between
`5f2c3037` and `8bbe6387`, outside the M1 review range, and M3 builds on
them, so they are reviewed here.

Compared: `openrtx/src/core/dcs.c`, `tests/unit/dcs.cpp`,
`platform/drivers/baseband/AT1846S.h` with RadioFoundry
`drivers/rf/subaudio/subaudio.c`, `core/radio/tones.c`,
`drivers/rf/at1846s/at1846s.c`.

### D1. `dcs_word()` ported from RadioFoundry (must rewrite, fixed)

- Ours (before): `dcs.c` defined `DCS_GOLAY_POLY 0xC75` and `DCS_MARKER 0x800`
  with the comment "Bits 11:9 of the word = 100", then: data = marker | code,
  shift left by 11, long division from bit 22 down to bit 11, return
  remainder << 12 | data.
- Reference: `subaudio.c:6-19`, `subaudio_dcs_word()`: the same two macro
  names, the same values, the comment "word bits 11:9 = 100" and the same
  loop, line for line. Our version only replaced the literals 11 and 12 by
  named macros. The source was cited, and RadioFoundry is MIT, so there is no
  licence problem, but the clean-room rule forbids porting whatever the
  licence.
- Action: `e969bc22` "core: dcs: compute the Golay parity with our own
  encoder". The parity now comes from a shift-register (systematic cyclic)
  encoder with the generator's taps (`GOLAY_TAPS 0x475`, the generator without
  its x^11 term), with our own names and comment. The citation is kept for the
  choice of generator. Same result for all 512 9-bit codes (checked on the
  host before the change and by `tests/unit/dcs.cpp`, which still checks 023
  against the datasheet value 0x763813 and the Golay syndrome of every word).
- The code table (104 codes) is the same as `tones_dcs[]` in `tones.c`. It is the
  standard DCS list, a fact; a comment saying so was added. The test's
  `syndrome()` helper is textbook polynomial division, written to check the
  encoder: fine.

### D2. `setCdcssWord()` comment paraphrased a RadioFoundry code comment (should reword, fixed)

- Ours (before): `AT1846S.h:431-436`, "The chip sends the register value from
  bit 22 and compares received bits in that order, while DCS sends bit 0 of
  the word first: the register takes the word bit-reversed".
- Reference: `at1846s.c:369-371`, comment on `dcs_code_regs()`, the same
  sentence in nearly the same words and order.
- The fact (bit order, and that the datasheet example goes out reversed) is
  cited and listed as code-only, **verify on radio**, in
  [../hardware-facts.md](../hardware-facts.md) section 5.
- Action: `5792804d` "drivers: AT1846S: restate the CDCSS bit order comment":
  stated in our own words, citation kept, verify mark added. The bit-reverse
  loop is a generic idiom: fine.

### Other DCS checks (fine)

- Sub-audio register fields `TX_SUBAUDIO_MASK`, `TX_CTCSS`,
  `TX_CDCSS_NORMAL`, ... (`AT1846S.h:451-466`): values from RadioFoundry code,
  cited in place and marked verify on radio in hardware-facts section 5, row
  "CDCSS". Our names are not RadioFoundry's (`TX_SEL_KEEP`, `TX_DCS_NORMAL`).
- `TONE_CTCSS`, `TONE_DCS`, `TONE_DCS_INV` also appear in RadioFoundry board
  files: they name the obvious three cases; our `enum toneType` is shaped by
  the OpenRTX codeplug.

## M2 review fixes and M2b messenger fixes

Compared: changes to `OpMode_APRS`, `OpMode_CW`, `OpMode_POCSAG`,
`OpMode_RTTY`, `OpMode_SSTV`, `OpMode_M17`, `rtx.cpp`, `threads.c`,
`sms_history.c`, `ui.c` with opengd77-rt3s-experiments (CW, APRS, event
log), RadioFoundry (`core/radio`, `core/aprs`) and DB2OE.

Findings: none. The changes are fixes inside our own OpModes and the
messenger; no line or token window matches a reference outside our base.

## M3 dBm squelch, RSSI offsets, tone tail

Compared: `openrtx/src/core/rssi.c`, `rssi.h`, `OpMode_FM.cpp`,
`AT1846S.h` (`enableTxDcsTurnOff`, `disableTxSubaudio`), `radio_UV3x0.cpp`
(`radio_setToneTail`) with RadioFoundry `drivers/rf/at1846s/at1846s.c`
(`at1846s_tx_tail()`), DB2OE `OpMode_FM.cpp`, `radio_UV3x0.cpp` (CTCSS
tail), and the OpenGD77 forks' RSSI and S-meter code.

- DB2OE `OpMode_FM.cpp:272-282` and ours share the end-of-TX block
  (`audioPath_release`, `radio_disableRtx`, "Force squelch to be redetected"):
  that block is upstream OpenRTX, in our base at `5f2c3037` (moved by M3 into
  `stopTx()`). Fine.
- The DCS turn-off as a 134.4 Hz tone through the CTCSS select is the
  behaviour of RadioFoundry's `at1846s_tx_tail()`, recorded in
  `docs/specs/tone-tail.md` and hardware-facts open item 10 as "verify
  against a commercial radio". Ours is a separate pair of driver methods and
  a radio-level function. Fine.
- RSSI offset −137 dBm is cited (hardware-facts section 5, "ours / code").

## M4 channel scan and M5 dual watch

Compared: `core/scan.c`, `scan.h`, `scan_skip.c`, `hostlink_scan.c`,
`core/dualwatch.c`, `ui_scan.c`, `ui_dual.c` with RadioFoundry
`core/radio/scan.h`, `radio_sm.c` (scan and dual watch), OpenGD77-TA8BMO
`uiChannelMode.c`, `uiVFOMode.c` (scan, nuisance delete), md-uv390-firmware
(dual screen, row watch).

- Shared names: `SCAN_RESUME_CARRIER`, "nuisance delete", `scan_start`,
  `scan_stop`, `scan_config`. "Nuisance delete" and "carrier / time resume"
  are common scanner vocabulary (used by commercial radios and in the
  OpenGD77 manual); `scan_start`/`scan_stop` follow the module-prefix rule.
  RadioFoundry's engine is one `scan_t` with kinds, phases and actions
  inside the radio state machine; ours is an ops table driven by the UI
  thread with its own enums (`scanResume`, `scanPtt`, `scanAction`,
  `scanTime`, `scanListenKind`, ...). Structure differs. Fine.
- Timings (`SCAN_GUARD_MS`, listen times per mode) are marked estimates in
  `docs/specs/scan.md` and are settings. Fine.

## M6 band scope and fox hunt

Compared: `core/scope.c`, `foxhunt.c`, `gps.c` (distance, bearing),
`OpMode_Scope.cpp`, `hostlink_scope.c`, `hostlink_foxhunt.c`, `ui_scope.c`,
`ui_scope_settings.c`, `ui_foxhunt.c` with OpenGD77-TA2TWC `uiSpectrum.c`,
Phantom-OpenGD77 and OpenGD77-AES256 `spectrum.c`, OpenGD77-TA8BMO and
opengd77-rt3s-experiments `menuRSSIScreen.c` (fox hunt), RadioFoundry
`core/aprs/aprs_fmt.c` (distance).

Findings: none. Matching lines are UI idioms of our own base
(`ui_state->last_main_state = state.ui_screen`, key handling). The
haversine distance and the bearing are textbook formulas; `EARTH_RADIUS_M`
rounding is also in DB2OE `position.c`, which is upstream code. The names
shared with OpenGD77 (`barHeight`, `stepIndex`, "Waterfall") are generic.

## M7 FM receive audio over I2S on stock radios

Compared: `stm32_i2s.cpp`, `stm32_i2s.h`, `core/interpolator.hpp`,
`audio_MDx.cpp` with DB2OE `stm32_i2s.cpp`, `audio_MDx.cpp`,
opengd77-rt3s-experiments (I2S receive of audio modes).

Findings: none. DB2OE matches are upstream code in our base; the one
rt3s-experiments line is a saturation test (`if (value < -32768.0f)`).

## M8 HR_C6000 symbol TX and FM copy drivers

Compared: `C6000_symtx.cpp/.h`, `C6000_fmrx.cpp/.h`, `C6000_slots.cpp/.hpp`,
`C6000_halves.cpp/.hpp`, the additions to `HR_C6000.cpp/.h` with DB2OE
`C6000_symbols.cpp/.h`, `C6000_fmcopy.cpp/.h`, `C6000_modem.cpp`,
`HR_C6000.cpp/.h` (from upstream draft PR 596), and RadioFoundry
`docs/spec/modem-hrc6000.md` 10.3 and 10.6.

- **Method names shared with DB2OE (fine, recorded).** `startSymbolTx`,
  `stopSymbolTx`, `startFmCopy`, `stopFmCopy`, `readFmCopy` are also the
  names of DB2OE's `HR_C6000` methods. They describe the two chip sessions in
  RadioFoundry's spec vocabulary ("FM copy", section 10.6; symbol transmit,
  10.3), which both trees cite. DB2OE is GPL-3.0-or-later OpenRTX, the same
  project and licence, and is listed in hardware-facts.md line 72 as "code
  (behaviour only)". Signatures and contents differ (ours: `startSymbolTx(idle)`,
  `writeSymbols(half, data)`, `readFmCopy(first, data, count)`; DB2OE:
  `writeSymbolSlot(interrupt, symbols)`, `readFmCopy(samples)`), so no
  rename.
- **FM copy register sequence.** Ours (`HR_C6000.cpp`, `startFmCopy`) and
  DB2OE write 0x41, 0x36, 0x60, 0x34, 0x10, 0x81, 0x83 in the same order with
  similar comments. RadioFoundry `modem-hrc6000.md` 10.6 "Set-up" gives that
  order and those values in prose ("0x34 = 0x00 (every receive audio filter
  off)"); ours is cited to it and to hardware-facts 4a. A hardware fact from
  the allowed source: fine.
- **Stream drivers.** `syncPoint`, `stopReq`, the `wakeup` condition and the
  stop function shape come from our base `Cx000_dac.cpp` and the OpenRTX
  audio stream interface, which DB2OE also follows. Beyond that the designs
  differ: ours splits the slot and half logic into testable classes
  (`C6000Slots`, `C6000Halves`), selectable dibit maps and idle patterns,
  deviation scaling and a router to the other drivers; DB2OE has a single
  file per session with a fixed dibit function and an FIR interpolator.
  Fine.

## M9 M17 and YSF through the HR_C6000

Compared: `SymbolStream.cpp/.hpp`, `chip_modem.h`, the M17 and YSF
Modulator/Demodulator changes, `OpMode_M17.cpp`, `OpMode_YSF.cpp`,
`radio_UV3x0.cpp`, `hostlink.c` with DB2OE's M17 chip-modem path
(`OpMode_M17.cpp`, `M17/Modulator.cpp`, `M17/Demodulator.cpp`,
`radio_UV3x0.cpp`, `C6000_modem.cpp`).

- The added test in `tests/unit/M17_demodulator.cpp` matches DB2OE's
  `receivedFrames()`. That helper and `makeStream()` are in our base (upstream
  commits `bb2ad6f0`, `2499b27b`); the new test reuses our own pattern. Fine.
- `SYMBOL_RATE = 4800` is the M17 and YSF symbol rate. Fine.
- No other added line or window matches DB2OE.

## M10 SSTV receive

Compared: `protocols/SSTV/Decoder.cpp/.hpp`, `Discriminator.cpp/.hpp`,
`Modes.cpp/.hpp`, `rtx/sstv_rx.c/.h`, `OpMode_SSTV.cpp`, `rtxctl.py`
`sstv-save` with opengd77-rt3s-experiments `functions/sstvRx.c`,
`sstvRx.h`, `sstvStore.c`, `tools/opengd77_sstv.py`, RadioFoundry
`tools/rfoundry_debug.py`.

### S1. `flushPixel` is the reference's name for the same step (should reword, fixed)

- Ours (before): `Decoder::flushPixel()`, storing the mean of the
  accumulated frequency samples as one output pixel.
- Reference: `sstvRx.c:347`, `static void flushPixel(void)`, the same step.
- The bodies differ (ours: integer mean into a channel line; theirs: float
  mean through `segBuffer()` with a pixel index reset), but the name matches
  exactly.
- Action: `37feb112` "protocols: SSTV: rename flushPixel() to storePixel()".

### S2. Values in common with sstvRx.c (fine, recorded)

- Sync threshold 1350 Hz (`SYNC_BELOW`) and 10 missed syncs end the picture
  (`MAX_MISSES`); the reference has `F_SYNC_THRESH 1350.0f` and
  `MAX_LOST_SYNCS 10U`. 1350 Hz is the midpoint of the 1200 Hz sync and the
  1500 Hz black level; 10 is a tuning value. Recorded in
  `docs/specs/sstv-rx.md` (re-timing step) as values, verify on air.
- `SSTV_RX_WIDTH 160`: our module prefix (`sstv_rx.h`) and our display
  width; the reference uses 160 × 120, ours 160 × 128.
- Otherwise the decoders differ: ours mixes with a 1700 Hz complex LO and
  takes the phase difference (theirs: quadrature at 1900 Hz), keeps a
  512-sample lookahead ring and positions in 1/256 sample, and the mode
  tables are integer nanosecond times built from the Barber paper with
  their own scan layout. The spec cites every timing to that paper.

### S3. PNG writer in `rtxctl.py` (fine, citation added)

- `png_bytes()` and `rgb565_to_rgb()` resemble RadioFoundry
  `rfoundry_debug.py:2070-2104` and rt3s `opengd77_sstv.py:82-86`: a nested
  `chunk()` helper, `struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)`,
  `zlib.compress(raw, 9)`, RGB565 expansion by bit replication. All three
  are the minimal PNG of the specification: signature, IHDR, one IDAT,
  IEND, CRC-32 per chunk. Nothing beyond that is shared.
- Action: `d5a6fb15` "scripts: rtxctl: cite the PNG specification for the
  picture writer".

## M11 littlefs, log, file commands, codeplug on the file system

Compared: `core/fs.c`, `core/log.c/.h`, `hostlink_fs.c`, `hostlink_cps.c`,
`platform/drivers/CPS/cps_io_fs.c/.h`, `cps_io_native_MDUV3x0.c`,
`posix_file.c`, `nvmem_linux.c`, `rtxctl.py` file commands with RadioFoundry
`core/debuglink/` (`dl_fmt.h`, `debuglink.c`), `core/cps/`, `tools/`
(`cps_client.py`, `backup_codeplug.py`), opengd77-rt3s-experiments (event
log in flash), DB2OE `cps_rtxc_flash.c`, `nvmem_linux.c`, `backup.c`.

- No reference uses littlefs; `fs.c` is written against the library's own
  API (`lfs.h`, approved import in references.md).
- Matches with DB2OE `nvmem_linux.c` and `posix_file.c` are upstream code in
  our base. The `log.h` match with `dl_fmt.h` is the include list and a
  `format(printf, ...)` attribute. Fine.
- Abstract-window matches with RadioFoundry `debuglink.c` (hostlink.c,
  hostlink_fs.c) are byte packing and argument checks with every identifier
  hidden; read and found unrelated in structure and protocol. Fine.

## M11 USB mass storage

Compared: `core/msc.c/.h`, `interfaces/usb_disk.h`,
`platform/mcu/STM32F4xx/drivers/usb_msc.cpp`, `tests/unit/msc.cpp` with
OpenGD77-TA2TWC `GD77_firmware/usb/device/class/usb_device_msc*.c/.h` (NXP
SDK), RadioFoundry `third_party/tinyusb` (MSC class) and its USB stubs.

- Shared names `bmCBWFlags`, `dCBWDataTransferLength`, `cswStatus`,
  `requestSense`, `readCapacity`, `senseKey`: field and command names of
  the USB Mass Storage Bulk-Only Transport 1.0 and SCSI SPC/SBC, cited at the
  top of `msc.c`. The NXP class driver is a callback framework around a
  UFI command table; ours is a small state machine over chunk files on the
  file system. Fine.
- `getBe32`/`be32` byte helpers match RadioFoundry test code: generic.
- Side note, not clean room: `msc.c` defines its own `getLe32`/`putLe32`
  while `core/utils.h` already has them (M1); a later tidy-up could reuse
  those.

## fix-settings-storage and settings-candidates

Compared: `block_flags.c/.h`, `eeep.c/.h`, `nvmem_CS7000.c`,
`nvmem_Mod17.c`, `tests/unit/settings_storage.cpp`; the settings-candidates
changes (`rssi.c`, `input.c`, `ui.c`, `ui_menu.c`, `radio_UV3x0.cpp`,
`dmr_UV3x0.cpp`, `OpMode_YSF.cpp`) with RadioFoundry `core/settings/`, the
OpenGD77 forks' `menuSoundOptions.c` (mic gain), and DB2OE `settings.h`,
`radio_UV3x0.cpp`.

- `FM_MIC_GAIN_MIN/MAX` and `fmMicGain` also exist in the OpenGD77 forks
  and DB2OE: the obvious names for the setting. The ranges are ours,
  documented in `docs/specs/settings-candidates.md`, which also lists which
  defaults came from another firmware and which are estimates.
- `block_flags` shares a word with RadioFoundry NAND file names only.
- Fine.

## Commits on this branch

| Commit | Module | Change |
|---|---|---|
| `e969bc22` | core | DCS Golay parity by our own encoder, code list cited (D1) |
| `5792804d` | drivers | AT1846S CDCSS bit order comment restated, verify mark (D2) |
| `37feb112` | protocols | SSTV `flushPixel()` renamed `storePixel()` (S1) |
| `d5a6fb15` | scripts | PNG specification cited in `rtxctl.py` (S3) |
| this commit | docs | this report, `m1-clean-room.md`, SSTV spec values note (S2) |

Behaviour is unchanged: the Linux build passes all 54 unit tests and
`scripts/test_rtxctl.py`; every CM4 target and `openrtx_cs7000p` build;
`openrtx_mduv3x0p_mod` is 497120 / 2248 / 75816 bytes (text, data, bss)
before and after.
