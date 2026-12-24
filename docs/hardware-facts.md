<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# MD-UV390 Plus 10 W: Hardware Facts

What the implementation needs to know about the radio, each fact with its
source. Status: **doc** (chip manual or RadioFoundry `docs/spec`, prose),
**ours** (measured or built here), **code** (found only in a reference's
code: verify on radio), **unverified**. "RF" is RadioFoundry at `4f755642`
([references.md](references.md)).

## 1. Board and variant

| Fact | Source | Status |
|---|---|---|
| Target radio: TYT MD-UV390 Plus 10 W, built as `openrtx_mduv3x0p` (stock) and `openrtx_mduv3x0p_mod` (M17 mod). `PLATFORM_MDUV3x0P` on top of `PLATFORM_MDUV3x0` | `meson.build:560-566` | ours |
| The 10 W radio swaps two pins: backlight PC6 (PD8 on 5 W), PA select PD8 (PC6 on 5 W). A 5 W image on a 10 W radio, or the reverse, leaves the display dark except in TX | RF `hardware-mduv380.md` 3; our `pinmap.h` | doc |
| A radio cannot tell 5 W from 10 W by itself: security register 3 byte 0x1C is no marker | RF `hardware-mduv380.md` 4, 14 row 3 | doc |
| **Never flash a build of the other power variant.** The user's radio is the Plus 10 W | user; above | rule |
| One AT1846S and one HR_C6000: one receiver. "Dual watch" can only be fast switching | md-uv390-firmware `README.md:23-24`; RF `hardware-mduv380.md` 2 | doc |
| Plus 10 W power levels 1 / 5 / 10 W from factory low/mid/high scaled by VHF 0.65 / 1.25 / 1.40, UHF 0.70 / 1.20 / 1.35 | RF `hardware-mduv380.md` 8 (table row "10 W"); our `radio_UV3x0.cpp` | doc |
| PC3 is not connected on a stock radio (the mod wires the discriminator there) | RF `hardware-mduv380.md` 3 (unverified there) | unverified |

## 2. Memory (our build, 2026-12-23, `b8a04969`)

From `scripts/size_report.py` on the images and `linker_script_MDx.ld`
(baseline in `scripts/size_baseline.json`):

| Region | Size | `openrtx_mduv3x0p` | `openrtx_mduv3x0p_mod` |
|---|---|---|---|
| `flash` 0x0800C000 (1 MB − 48 KB boot − 128 KB settings): `.text`, `.ARM.exidx`, the load copy of `.data` | 868 352 B | 402 476 B (46.3 %) | 434 060 B (50.0 %) |
| `smallram` CCM 0x10000000: `.data` + `.bss` | 65 536 B | 16 448 B (25.1 %) | 33 592 B (51.3 %) |
| `largeram` 0x20000200: `.bss2` (framebuffer 160 × 128 × 2) | 130 560 B | 40 960 B | 40 960 B |
| Heap: `_end` to `_heap_end` (0x20020000), before thread stacks | | 89 600 B | 89 600 B |

- The 512-byte main stack is at 0x20000000, below `largeram`, not in the
  CCM (`_main_stack_top`, linker script line 49).
- Thread stacks come out of the heap. The peak heap use is now measurable
  on the radio: `rtxctl.py memory` (lowest free heap since boot); **not yet
  measured**.
- DMR takes about 25 KB of heap while it runs (`MDUV380_ARCHITECTURE.md`
  2.3); its codec thread has a 16 KB stack. Runtime heap use is in
  `state.heap_usage`; no measurement of the peak exists yet (**open**).
- OpenGD77 forks report only a few hundred bytes of free RAM; that is their
  layout, not ours (user note, unverified).
- Budget rule: a new feature allocates on the heap when its mode or screen
  starts and frees it at the end (AGENTS.md, Embedded Constraints); static
  CCM use per feature ≤ 1 KB unless the plan says otherwise.

## 3. Receive audio paths

| Path | What | Source | Status |
|---|---|---|---|
| Mod: discriminator → PC3 → ADC2 ch 13 | Flat baseband for M17, YSF, data RX (`CONFIG_DATA_RX`) | our `audio_MDx.cpp`, `hwconfig.h` | ours |
| Stock: HR_C6000 PCM on I2S3 (WS on PA15, clocked by the chip) | FM RX audio at 8 kHz reaches the MCU on stock radios; a fork decodes APRS AFSK, SSTV, DTMF and CW from it | rt3s-experiments `interfaces/i2s.c:133-184`, `functions/aprsRx.c:5`, `sstvRx.h:2` | code: **verify on radio** |
| Stock: HR_C6000 FM receive copy | The chip's own FM demodulator output, 2 × 256 samples, 16-bit big endian, 8 kHz, in page 2 at 0x030; interrupt 0x82 bit 1 each 32 ms; band 0–2750 Hz flat; chip stays in FM for the session | RF `modem-hrc6000.md` 10.6 | doc |
| The Plus 10 W receives every 4FSK profile (P25 measured) through the FM copy, not the correlator records, which spoil symbols around each sync on this radio | RF `hardware-mduv380.md` 3.1 | doc (one radio) |
| Our docs said stock radios "receive nothing in software" | `hwconfig.h:56-60`, `MDUV380_MODE_PLAN.md` | **outdated**: corrected by the two rows above, pending a radio test |

## 4. HR_C6000 transmit of 4FSK symbols (physical layer mode)

| Fact | Source | Status |
|---|---|---|
| The chip modulates symbols written to TX RAM page 2 0x00-0x23 / 0x24-0x47, 144 symbols (288 bits) per 30 ms slot, alternating halves | RF `modem-hrc6000.md` 10.3 | doc |
| Write only the half the next slot reads; the modulator rests ≈ 3 kHz low outside a TX slot, so key the PA at the second interrupt and send data from the third | RF `modem-hrc6000.md` 10.3 | doc |
| Deviation: Mod1 (0x46) ≈ 23.8 Hz per step; Mod2 (0x45) keeps ≈ 0.51 of Mod1; scale the calibrated pair by target / 1944 Hz; for C4FM the target is deviation / 0.946 | RF `modem-hrc6000.md` 10.3 | doc |
| 2400 symbols/s: TX only (receive at half rate never synced) | RF `modem-hrc6000.md` 10.1 | doc |
| Register set-up sequences for TX (10.3), RX (10.2) and the FM copy (10.6); close restores the DMR receive set-up | RF `modem-hrc6000.md` 10.2-10.6 | doc; values to be taken from there at implementation time |
| A working implementation of both exists in the DB2OE fork (`C6000_symbols`, `C6000_fmcopy`), from upstream draft PR 596 | DB2OE `platform/drivers/audio/C6000_symbols.h`, `C6000_fmcopy.h`; commits `75f22bfa`, `c0e5f7f0` | code (behaviour only) |
| M17 through the chip modem lowered symbol EVM from ≈ 6 % to ≈ 4 % on one RT3S; radios with a stored DMR calibration ≥ 204 get too little deviation | DB2OE `README.md` "Features", "Known limitations" | doc (one radio) |

## 5. AT1846S

| Fact | Source | Status |
|---|---|---|
| RSSI is reg 0x1B bits 15:8, dBm = value − 137 (OpenRTX); reg 0x1B low byte is noise | our `AT1846S.h:221-225`; RF `at1846s.c` `at1846s_read_signal()` | ours / code |
| Digital modes rewrite 0x15, 0x32, 0x33, 0x3A, 0x3C, 0x3F, 0x41-0x44, 0x48 (and 0x05, 0x0F on DMR); FM restored only 0x58, 0x40 until `9efeb5e3` | our `AT1846S_UV3x0.cpp` | ours |
| 0x05 and 0x0F (page 0) are undocumented; FM values not known | our code; RF `hardware-mduv380.md` 2 ("0x0F = 0x8A24" at init) | unverified |
| CDCSS: word in 0x4B/0x4C bit-reversed, bit clock in 0x4A, TX select in 0x4E bits 10:6, RX detect select in 0x3A bits 4:0, flags in 0x1C bits 7/6 | RF `drivers/rf/at1846s/at1846s.c:122-127, 369-467` (code) | code: **verify on radio** |
| DCS 023 Golay word 0x763813 (AT1846S and FD6818 datasheet example) | RF `drivers/rf/subaudio/subaudio.h` comment | doc (quoted) |
| FM 25 kHz reaches only ≈ 3.5 kHz deviation at 0 dB mic gain in OpenRTX | DB2OE `README.md` "Known limitations" | doc (one radio) |
| Receive is possible 134-136, 200-260, 480-520 MHz per the datasheet; FM only, receive only | RF `hardware-mduv380.md` "Receive past the rated bands" | doc |

## 5a. Bootloader

| Fact | Source | Status |
|---|---|---|
| Entered by holding PTT and side key 1 at power on; USB 0483:df11, "AnyRoad Technology Digital Radio in USB mode" | RF `hardware-mduv380.md` 11; `radio_tool -l` on the user's radio, 2026-12-23 | ours |
| No software flag: stays in DFU only for the key combination or an initial stack pointer at 0x0800C000 failing `(SP & 0x2FFE0000) == 0x20000000` | RF `hardware-dm1701.md` 15.4 (DM-1701 dump); `rtxctl.py dfu` on the user's radio, 2026-12-23 | ours: clearing bit 29 keeps the MD-UV390 Plus in DFU |
| Read protection level 1, so ST's ROM DFU would mass-erase the flash | RF `hardware-dm1701.md` 15.4 (measured on a DM-1701) | doc; assumed for the MD-UV3x0, **verify on radio** |
| `radio_tool` erases and writes sectors 3-7 from 0x0800C000 | its output, 2026-12-23 | ours |

## 6. Storage

| Fact | Source | Status |
|---|---|---|
| Settings and VFO live in internal flash sector 11 (128 KB); erasing it stalls the CPU 1-2 s (single bank, XIP) | our `nvmem_settings_MDx.c`; review finding (progress file) | ours (stall time: STM32F405 datasheet, unverified) |
| SPI NOR flash 16 MB | RF `hardware-mduv380.md` intro | doc |
| TYT codeplug: 0x002000-0x03FFFF and 0x110000-0x19FFFF (channels 0x110000 × 3000, contacts 0x140000 × 10000) | RF `codeplug-stock-tyt.md:28, 119-120` | doc |
| TYT user-ID database (CSV firmware) extent: **not known**; our inbox writes 0xF00000-0xF3FFFF | our `sms_history.c:412`; review finding | **open** |
| Security registers hold calibration (0x1000, 0x2000) | RF `hardware-mduv380.md` 8 | doc |

## 7. Timing and concurrency

| Fact | Source | Status |
|---|---|---|
| HR_C6000 interrupts: timeslot PC0 (30 ms), system PC1, RF TX PC2 | our `MDUV380_ARCHITECTURE.md` 2.2; RF `modem-hrc6000.md` 4 | ours / doc |
| I2S3 is shared by: stock mic (our `stm32_i2s.cpp`), DMR vocoder PCM, the stock RX tap | ours; rt3s `i2s.c:115-117` (sound takes I2S over from APRS RX) | code |
| TIM5: OOK/CW pulse timer; TIM3 CH3: PWM to the modulator; beep PWM PC8 | our `radio_UV3x0.cpp`, `audio_MDx.cpp`; RF `hardware-mduv380.md` 3 | ours / doc |
| Row watch used by one fork: peek at the other side every 1.5 s, only after 3 s of quiet on the active side | md-uv390-firmware `uiDualScreen.c:156-157`, README "Row watch" | code (behaviour) |
| A fast RSSI sweep needs bounded busy time per call; one fork does it inside a critical section from the host link | Phantom `functions/spectrum.c:1-17` | code (behaviour) |

## 8. To verify on the radio (review list)

1. Stock I2S RX tap carries FM audio usable for AFSK 1200 and SSTV (section 3).
2. FM copy on this Plus 10 W: band, level, interaction with DMR afterwards
   (section 3, RF 10.6 "not checked: sensitivity").
3. AT1846S CDCSS bit order and registers (section 5); already implemented
   in `fee58532`, untested.
4. AT1846S 0x05 / 0x0F values for FM.
5. Settings sector erase time.
6. SPI flash 0xF00000 free on a radio with a TYT user-ID database.
7. FM deviation at 25 kHz (3.5 kHz reported by DB2OE).
8. ~~The MD-UV3x0 bootloader stays in DFU for a bad initial stack
   pointer~~: confirmed 2026-12-23 (section 5a).
9. RSSI offsets per band against a signal generator, and the squelch
   opening within 2 dB of its dBm setting (M3,
   `docs/progress/m3-signal-dcs.md`).
10. Tone tail: AT1846S 0x4E CTCSS select with 0x4A = 134.40 Hz as the DCS
    turn-off; tone off with carrier for CTCSS (M3).
