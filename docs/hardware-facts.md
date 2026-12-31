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

**These are the numbers of the start.** Those of now are in
[memory-use.md](memory-use.md). On the MD-UV3x0 the settings are files since, and
their 128 KB belong to the program: 976 KB of flash.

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
| FM RX audio on that tap: about 300 to 3000 Hz (-3 dB) with 6 dB/octave de-emphasis; -6 dB at 3.4 kHz, -12 dB at 3.8 kHz, below 280 Hz over 20 dB down. 12.5 and 25 kHz differ by about 1 dB. So 1200 baud AFSK/MSK and voice fit; CTCSS, DCS and 4FSK do not | ours: open-squelch noise at 433.475 MHz over USB sound, `scripts/audio_spectrum.py`, 2026-12-30 | measured on one radio, without a carrier |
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
| Register set-up and close sequences for symbol TX and the FM copy | section 4a | doc |
| A working implementation of both exists in the DB2OE fork (`C6000_symbols`, `C6000_fmcopy`), from upstream draft PR 596 | DB2OE `platform/drivers/audio/C6000_symbols.h`, `C6000_fmcopy.h`; commits `75f22bfa`, `c0e5f7f0` | code (behaviour only) |
| M17 through the chip modem lowered symbol EVM from ≈ 6 % to ≈ 4 % on one RT3S; radios with a stored DMR calibration ≥ 204 get too little deviation | DB2OE `README.md` "Features", "Known limitations" | doc (one radio) |

## 4a. HR_C6000 session sequences

From RF `modem-hrc6000.md` at `4f755642`, read 2026-12-24, restated. All
registers are page 4 unless noted. Bit names are those of RF section 2
("Registers used"), which takes them from the chip manual.

### Register bits used

| Reg | Bits (RF 2) | Values used here |
|---|---|---|
| 0x10 | 7 FM (1) / DMR (0); 6 Tier II; 5 timeslot mode; 4-3 layer (00 physical, 01 layer 2); 2 relay; 1 aligned; 0 slot | 0x66 physical layer (RF 10.3); 0x80 FM (RF 2, 8, 10.6); 0x6E DMR (RF 2, 3.1) |
| 0x20 | access policy, 2-bit fields: 00 impolite | 0x00 (RF 10.3) |
| 0x21 | bits 7-4 access fields as 0x20; bit 1 clears the vocoder encode buffer (self-clearing); bit 0 the decode buffer | 0x02: impolite, clear the encode buffer (RF 2, 10.3) |
| 0x22 | encode start / stop, decode start / stop, I2S mode; **bit positions not given** | 0x86 "start encode, I2S" (RF 2, 10.3); 0x06 after init (RF 3 step 3) |
| 0x34 | FM receive audio filters | 0x00 every filter off (RF 10.6) |
| 0x36 | FM audio feed-through: 0x02 on, 0x00 off | 0x00 for an FM copy session (RF 10.4 rule 1, 10.6) |
| 0x40 | 7 TxEn; 6 RxEn; 5 master (1 = own timing); 4 layer 2 slot; 3 CRC by MCU; 1-0 decode mode (11 normal) | 0xE3 own timing (RF 10.3); 0xC3 passive timing (RF 10.6); 0x43 receive only, passive, the manual's receive default (RF 2) |
| 0x41 | 7 send in the next slot; 6 receive in the next slot; 5 drop sync; 4 begin voice layer 2; 3 deframe without CC match | 0x00 neither; 0x80 send (RF 10.3); 0x40 receive (RF 2) |
| 0x60 | 7 analog voice TX | 0x00 off (RF 10.6) |
| 0x81 | interrupt mask for 0x82, 0 = masked | bit 1 set for the FM copy (RF 10.6) |
| 0x83 | interrupt clear: write the 0x82 bits | 0xFF clears all (RF 2, 10.6) |
| 0x45 / 0x46 | Mod2 / Mod1 amplitude | the calibrated pair the radio set for the channel; the DMR pair in DMR (RF 2, 10.3) |

The timeslot, system and RF TX interrupt lines are edge triggered, falling
edge (RF 1, 4.4). The timeslot interrupt stops only when TxEn and RxEn are
both clear (RF 4.1).

### Symbol transmit (RF 10.3)

Set-up, in this order:

| Step | Write | Meaning |
|---|---|---|
| 1 | 0x41 = 0x00 | nothing in the next slot |
| 2 | 0x10 = 0x66 | physical layer mode (bits 4-3 = 00), Tier II, timeslot mode, relay, aligned |
| 3 | 0x20 = 0x00, 0x21 = 0x02 | impolite access, encode buffer cleared |
| 4 | 0x22 = 0x86 | encoder start, I2S |
| 5 | page 2 0x00-0x23 and 0x24-0x47 | the idle pattern in both TX RAM halves |
| 6 | 0x40 = 0xE3 | TX and RX on, own timing |

- The first timeslot interrupt comes up to 30 ms after step 6, then one
  every 30 ms.
- Each half is 288 bits, sent from bit 7 of its first byte. The chip reads
  a half while it sends it: a half written at the interrupt that starts
  its own slot loses about its first 32 bits.
- At each interrupt: write the half the **next** slot reads, then 0x41 =
  0x80. Counting interrupts from step 6 (the first is 1), interrupt n sets
  up slot n + 1, which reads 0x00-0x23 when n is odd. 0x42 does not tell
  the halves apart.
- Outside a transmit slot the modulator rests about 3 kHz below the
  channel. So interrupt 1 writes idle (slot 2), the PA is keyed at
  interrupt 2 as slot 2 starts, and interrupt 2 writes the first data,
  which goes on air in slot 3. The PA stays on for the whole transmission.
- The RF TX interrupt comes once per key-up in this mode, anywhere in the
  slot; it keys nothing before slot 2.
- End: the last data half padded with idle, one idle slot after it, the PA
  off at the next interrupt (about 28 ms of idle after the last symbol).
  Then the deviation pair back and the receive set-up. No timeslot
  interrupt for 200 ms ends the transmission the same way.
- The idle pattern is the profile's (RF 10.3 "the profile's idle"): a
  software choice, not a chip value.
- Which dibit is which symbol in the TX RAM is not stated. The chip sends
  the DMR sync patterns of page 1 0x04-0x09 bit exact as ETSI's (RF 2), so
  the ETSI TS 102 361-1 table 10.3 mapping is assumed: **verify on radio**.
- Deviation: see section 4. Example (RF 10.3): calibrated Mod1 / Mod2
  0x52 / 0x2A give 1800 Hz as 0x4C / 0x27 and 2400 Hz as 0x65 / 0x34;
  Mod1 above 0x65 is not checked. 0x04 moves the carrier about +24 Hz a
  step; 0x47 and 0x48 do nothing in this mode.
- 2400 symbols/s has no set-up of its own: the profile runs at 4800/s with
  each symbol sent twice (RF 10.1 "RATE_DOUBLED"; RF `air-interface.md` 4,
  `AIR_FIT_RATE_DOUBLED`).
- Close in RF: the DMR receive set-up (0x10 = 0x6E, the MS sync pattern in
  the correlator at page 1 0x47-0x4C, 0x40 = 0xC3) and the receiver
  restart of RF 5.1. The correlator pattern is written only by RF's
  physical layer receive (10.2), which we do not use.

### FM copy (RF 10.6)

Set-up, in this order; read 0x34 and 0x81 first, to write them back at
close:

| Step | Write | Meaning |
|---|---|---|
| 1 | 0x41 = 0x00 | nothing in the next slot |
| 2 | 0x40 = 0xC3 | passive timing |
| 3 | 0x36 = 0x00 | no FM receive audio to the speaker (RF 10.4 rule 1: before 0x10) |
| 4 | 0x60 = 0x00, 0x34 = 0x00 | no analog TX; every receive audio filter off |
| 5 | 0x10 = 0x80 | FM |
| 6 | 0x81: set bit 1 | unmask the FM copy interrupt |
| 7 | 0x83 = 0xFF | clear all interrupt flags |

- Page 2 from 0x030: two halves of 256 samples, 16-bit big endian, 8 kHz;
  0x82 bit 1 each time a half is full, every 32 ms. The manual's TX and RX
  RAM tables give the two FM buffers as 0x030-0x22F and 0x230-0x42F,
  512 bytes each, on page 2 with 11-bit addresses (RF 8.1). Burst reads
  auto-increment while CS stays low, for any address width (RF 1.1).
- The interrupt does not say which half: the half whose last sample
  changed is the full one; both or neither changed, the other half than
  the last one.
- With 0x10 back at its DMR value the RAM stops filling: the chip stays in
  FM for the session.
- After a transmission (set-up of 10.3), run the copy set-up again: left
  at 0xE3, 0x40 garbled the samples (about a third of YSF frames with
  errors, measured on a radio).
- No half for 200 ms: run the set-up again (it clears 0x82); the next half
  is a gap.
- Band 0-2750 Hz flat (-3 dB edge through the RF chip); positive is above
  the carrier; counts per kHz not known.
- The codec's PCM stream to the MCU keeps running in this set-up.

### Close on this radio (ours)

RF closes into the DMR receive set-up because its sessions run under DMR.
Ours run inside the FM-type OpModes (M17, YSF), where `fmMode()` leaves
0x10 = 0x80. So both sessions close into our FM receive set-up, the
values `dmr_UV3x0.cpp` writes when it leaves DMR ("Back to the OpenRTX FM
defaults") and that `init()` and `fmMode()` leave: 0x41 = 0x00 first,
then 0x40 = 0x43, 0x10 = 0x80, 0x41 = 0x40; symbol TX also 0x22 = 0x06,
the FM copy also 0x36 = 0x02 and its saved 0x34 and 0x81. **Verify on
radio**: FM and M17 receive after each session, and 0x22 = 0x06 stopping
the encoder started by 0x86 (its bits are not documented to us).

## 5. AT1846S

| Fact | Source | Status |
|---|---|---|
| RSSI is reg 0x1B bits 15:8, dBm = value − 137 (OpenRTX); reg 0x1B low byte is noise | our `AT1846S.h:221-225`; RF `at1846s.c` `at1846s_read_signal()` | ours / code |
| Digital modes rewrite 0x15, 0x32, 0x33, 0x3A, 0x3C, 0x3F, 0x41-0x44, 0x48 (and 0x05, 0x0F on DMR); FM restored only 0x58, 0x40 until `9efeb5e3` | our `AT1846S_UV3x0.cpp` | ours |
| 0x05 and 0x0F (page 0) are undocumented; FM values not known | our code; RF `hardware-mduv380.md` 2 ("0x0F = 0x8A24" at init) | unverified |
| CDCSS: word in 0x4B/0x4C bit-reversed, bit clock in 0x4A, TX select in 0x4E bits 10:6, RX detect select in 0x3A bits 4:0, flags in 0x1C bits 7/6 | RF `drivers/rf/at1846s/at1846s.c:122-127, 369-467` (code) | verified with an SDR; a code is taken only when TX or RX starts |
| CTCSS phase: no register known. 0x4A changed for 20 ms by 25 Hz turns the tone by 180 degrees, if its generator keeps the phase over the write | `core/tone_tail.h` | unverified |
| DCS 023 Golay word 0x763813 (AT1846S and FD6818 datasheet example) | RF `drivers/rf/subaudio/subaudio.h` comment | doc (quoted) |
| Tones from the MCU through LINE_IN (APRS, RTTY, CW, Hell, DTMF, SSTV) on the MD-UV390 Plus: 0.85 kHz deviation with +6 dB input gain and the calibrated Q; 2.8 kHz with +12 dB and 175 % of Q, about 2.3 kHz with 125 % | SDR, 433.5 MHz, 2026-12-31 | ours |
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
| Settings and VFO of the MD-380, DM-1701 and MD-9600 live in internal flash sector 11 (128 KB; program space on the MD-UV3x0); erasing it stalls the CPU 1-2 s (single bank, XIP) | our `nvmem_settings_MDx.c`; review finding (progress file) | ours (stall time: STM32F405 datasheet, unverified) |
| SPI NOR flash 16 MB | RF `hardware-mduv380.md` intro | doc |
| TYT codeplug: 0x002000-0x03FFFF and 0x110000-0x19FFFF (channels 0x110000 × 3000, contacts 0x140000 × 10000) | RF `codeplug-stock-tyt.md:28, 119-120` | doc |
| TYT user-ID database (CSV firmware) extent: **not known**; our inbox wrote 0xF00000-0xF3FFFF before the file system | our `sms_history.c:412`; review finding | no longer matters: the file system takes the whole flash |
| Security registers hold calibration (0x1000, 0x2000) | RF `hardware-mduv380.md` 8 | doc |

## 7. Timing and concurrency

| Fact | Source | Status |
|---|---|---|
| HR_C6000 interrupts: timeslot PC0 (30 ms), system PC1, RF TX PC2 | our `MDUV380_ARCHITECTURE.md` 2.2; RF `modem-hrc6000.md` 4 | ours / doc |
| I2S3 is shared by: stock mic (our `stm32_i2s.cpp`), DMR vocoder PCM, the stock RX tap | ours; rt3s `i2s.c:115-117` (sound takes I2S over from APRS RX) | code |
| TIM5: OOK/CW pulse timer; TIM3 CH3: PWM to the modulator; beep PWM PC8 | our `radio_UV3x0.cpp`, `audio_MDx.cpp`; RF `hardware-mduv380.md` 3 | ours / doc |
| Row watch used by one fork: peek at the other side every 1.5 s, only after 3 s of quiet on the active side | md-uv390-firmware `uiDualScreen.c:156-157`, README "Row watch" | code (behaviour) |
| Reading RSSI (AT1846S 0x1B) over the software I2C waits about 240 us in delays alone (`i2c_readReg16()` in `AT1846S_UV3x0.cpp`, counted, not measured): one look for each short pulse of a remote with the CPU doing nothing else, so the OOK receiver does not use it | ours | code |
| A keyed carrier can be read from the discriminator: noise without it, a steady level with it. Seen in a recording of a real 433 MHz remote and a sensor over the USB sound card, 8 kHz, -72 to -83 dBm with noise at -92 | ours, 2026-12-31 | radio |
| A fast RSSI sweep needs bounded busy time per call; one fork does it inside a critical section from the host link | Phantom `functions/spectrum.c:1-17` | code (behaviour) |

## 8. To verify on the radio (review list)

1. Stock I2S RX tap carries FM audio usable for AFSK 1200 and SSTV (section 3).
2. FM copy on this Plus 10 W: band, level, interaction with DMR afterwards
   (section 3, RF 10.6 "not checked: sensitivity").
3. AT1846S CDCSS bit order and registers (section 5); already implemented
   in `fee58532`, untested.
4. AT1846S 0x05 / 0x0F values for FM.
5. Settings sector erase time.
6. ~~SPI flash 0xF00000 free on a radio with a TYT user-ID database~~: the file
   system takes the whole flash.
7. FM deviation at 25 kHz (3.5 kHz reported by DB2OE).
8. ~~The MD-UV3x0 bootloader stays in DFU for a bad initial stack
   pointer~~: confirmed 2026-12-23 (section 5a).
9. RSSI offsets per band against a signal generator, and the squelch
   opening within 2 dB of its dBm setting (M3,
   `docs/progress/m3-signal-dcs.md`).
10. Tone tail: AT1846S 0x4E CTCSS select with 0x4A = 134.40 Hz as the DCS
    turn-off; tone off with carrier for CTCSS (M3).
11. HR_C6000 TX RAM dibit mapping, and FM / M17 receive after a symbol TX
    or FM copy session (section 4a).

## AT1846S: from transmit to receive
Switched straight from TX to RX, the AT1846S received off frequency until the
next configuration (MD-UV390 Plus, 433.5 MHz, 2026-12-31): the level was right,
but the HR_C6000 decoded nothing after a packet had been sent. Through "off"
(register 0x30, bits 5 and 6 clear), with the frequency set there, it decodes
again: every request sent after an own transmission was answered. The best
offset of the SDR moved up by several 100 Hz with this.
`radio_enableRx()` in `radio_UV3x0.cpp` does so for all modes. The drivers of
the other radios still switch directly; not tried there.

## AT1846S: from receive to transmit
Switched to TX on the MD-UV390 Plus (433.5 MHz, 2026-12-31) the carrier starts
about 6 kHz high and needs 50 ms to settle, and 20 ms more after the PA comes
on. With the PA on at once this ran into the preamble of M17 (many of its
packets reached a CC1101 damaged). `radio_enableTx()` now switches the chip first
and the PA 50 ms later. Starting the audio stream before the switch is worse:
the input then drifts for 200 ms.

## AIS (ships): can this radio receive it?
From the code and the facts above; nothing was built or measured. The signal is
that of Recommendation ITU-R M.1371-1
(<https://www.itu.int/rec/R-REC-M.1371/en>), annex 2, chapters 2 and 3:
161.975 and 162.025 MHz, 25 kHz channels, 9600 bit/s GMSK with NRZI, transmit
BT 0.4, modulation index 0.5 (2.4 kHz deviation), slots of 26.67 ms with a
training sequence of 24 bits.

| Question | Answer |
|---|---|
| Tuning | Yes: inside the VHF band |
| Bandwidth needed after the FM demodulator | Alternating bits are 4800 Hz; the Gaussian filter is 3 dB down at 0.4 x 9600 = 3840 Hz. About 4 kHz has to pass, and the phase with it |
| Stock radio, FM audio on I2S | No: 300 to 3000 Hz, 12 dB down at 3.8 kHz, 8 kHz sampling |
| Stock or mod, FM copy of the HR_C6000 | No: 0 to 2750 Hz, 8 kHz sampling, less than one sample a bit |
| Mod, discriminator to PC3 | Not known. The fastest signals used there are 4800 symbols a second (M17, System Fusion, RS41), so only the band up to 2.4 kHz is proven. The AT1846S has no wider setting than 25 kHz, and its audio output above that was never measured |
| Sampling with the mod | 24 kHz is 2.5 samples a bit, 48 kHz would be 5, as RS41 has |
| Short bursts | The path is AC-coupled and our DC filter (`dsp_dcBlockFilter`, pole 0.995) takes 8 ms at 24 kHz to settle, the training sequence lasts 2.5 ms: it needs a receiver of its own that finds the level in each burst |
| Two channels | One receiver: one of the two, so about half of the reports |

So: not on a stock radio; with the mod only perhaps. Before any code, measure
the band of the discriminator output: a signal generator or an SDR with FM tones
of 1 to 6 kHz at 2.4 kHz deviation, 25 kHz bandwidth, and the level at PC3. If
4 kHz is less than 3 dB down it is worth a decoder; with 6 dB or more an
equaliser would be needed, and weak ships would be lost.

## FSK sensors and tyre sensors: can this radio receive them?

Not with what is there; nothing was built (2026-12-31).

- The baseband is 24 kHz, 16-bit, from the discriminator of a receiver at most
  25 kHz wide (about +-8 kHz, simulated).
- Many sensors with FSK send 17.24 kbit/s with +-30 to 60 kHz of deviation. The
  signal is several times wider than the filter, and 24 kHz has 1.4 samples a
  bit. A sensor would need some 4.8 kbit/s and +-5 kHz or less.
- Tyre sensors send some 10 to 20 kbit/s, mostly Manchester: a half bit is 25 to
  50 us, one sample. Those with FSK are also too wide.
- For the keyed ones the limit is the noise of the discriminator: pulses below
  250 us are not read ([ook-rx.md](specs/ook-rx.md)). So the AcuRite 5-in-1 and
  00592TXR, with pulses of 0.2 and 0.4 ms, will work badly or not at all.

The rates are common knowledge of such devices, not from a data sheet read here.
