<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M9: M17 and System Fusion on Stock Radios

Branch `m9-digital-on-stock`, from `m8-hrc6000` at `33cc82dc`. Spec:
[digital-on-stock.md](../specs/digital-on-stock.md), on the drivers of
[hrc6000-symbol-tx.md](../specs/hrc6000-symbol-tx.md) and
[hrc6000-fm-copy.md](../specs/hrc6000-fm-copy.md). Written without opening
the reference repos: our docs, our code and RF's facts as restated in
`docs/hardware-facts.md` 4a.

## Status

Built and tested on the host; nothing flashed or transmitted.
`CONFIG_M17_CHIP` and `CONFIG_YSF_CHIP` are defined nowhere (off by
default); set with `-D`, or in the MD-UV3x0 `hwconfig.h`, they put M17 and
System Fusion in the mode cycle of `openrtx_mduv3x0p` (no mod), turn on the
M8 drivers (`CONFIG_HRC6000_SYMBOLS`, `CONFIG_HRC6000_FMCOPY`) and
`CONFIG_CHIP_MODEM`. On the mod builds they add the chip path next to the
MCU path, chosen at run time by a debug setting (MCU by default).

Round 2 (settings, on top of `cf0ecbd8`): the deviations of M17, YSF and
DMR and the undecided constants of M8 and M9 are menu settings, today's
values by default; see "Settings" below.

Size (`arm-miosix-eabi-size`, text / data / bss, against `33cc82dc`):
- Flags off: `openrtx_mduv3x0p` 403824 / 1968 / 56544, +8 B text (the
  host link's ENOTSUP case); `_mod` +32 B text.
- Flags on (`-DCONFIG_M17_CHIP -DCONFIG_YSF_CHIP`), `openrtx_mduv3x0p`:
  433308 / 2040 / 62656, +29492 B text, +72 B data, +6112 B bss: mostly the
  M17 and YSF modes themselves (codec, OpModes, `rtx` state) now built on
  the stock target; the M9 code alone (to `bedb62b2`) is +3700 B text.
- `scripts/size_report.py` passes on all four images (its baseline
  `afc8da5a` predates M8, so its change column is not M9's).
- Every commit built (`openrtx_linux`, `_mduv3x0p`, `_mod`, flags off and
  on), log of sizes per commit in the session notes.

Tests: `meson test` 39/39 (new cases inside the M17 demodulator and YSF
modem tests), `scripts/test_rtxctl.py` 19/19, `scripts/test_size_report.py`;
every commit builds `openrtx_linux`, `openrtx_mduv3x0p` and `_mod`, flags
off and on. Host link checked on the emulator: `rtxctl.py c6000 status`
answers ENOTSUP there, as on any build without the flags.

Round 2 sizes (text / bss, against `cf0ecbd8`):
- Flags off: `openrtx_mduv3x0p` 404640 / 56568 (+816 text: the deviation
  settings, their menu entries and host link ops); `_mod` 436444 / 73744
  (+1016).
- Flags on, `openrtx_mduv3x0p` 437260 / 62720 (+3952 against 433308:
  options, menu, and the MCU path now linked beside the chip path);
  `_mod` with the flags (new: chip path selectable) 443608 / 73936.
- `size_report.py` passes on all four; every commit `6ddaccb4..6a4dbe89`
  builds `openrtx_linux`, `_mduv3x0p` and `_mod`, flags off and on.
- Tests: `meson test` 39/39 (new cases in `C6000_slots` and
  `C6000_halves`), `test_rtxctl.py` 20/20, `test_size_report.py`.
- Emulator: `rtxctl.py c6000 deviation m17|ysf|dmr [hz|default]` reads and
  writes the settings, ERANGE above 4000 Hz, kept across a restart;
  `c6000 options` and `status` ENOTSUP there (no modem).

## In progress

Nothing: round 2 is complete up to the radio checks.

## Next step

The radio checks below (approval needed), trying the setting variants.
At the merge onto `mduv3x0p`: `settings_t` gets fields from other
branches too (the settings-candidates branch); keep every branch's fields
in merge order at the end, and re-check the SOURCE_RTX note below, now
that the mod builds route through the C6000 drivers as well.

## Settings (round 2)

All appended at the end of `settings_t`, checked at boot (out-of-range
deviations and a gain of 0 read from an older block fall back to the
defaults), passed to the rtx thread in `rtxStatus`. Menu: Settings > Radio,
after Pulse PA Lead; the debug ones are prefixed "Dbg" (there is no debug
section). Names are literals, as the other radio settings; no string table
entries, so `stringsTable_t` is unchanged. Host link: 0x65 ops 0x01 to 0x04.

| Setting | Default | Variants | Where |
|---|---|---|---|
| M17 Deviation | 2400 Hz | keys 1-5: 2400, 2200, 2600, 2000, 2800; arrows 10 Hz, # + arrows 100 Hz; 1000-4000 | chip path (Mod1/Mod2 scale) and MCU path (RRC gain) |
| YSF Deviation | 2700 Hz | 2700, 1800, 2400, 3000, 2000 | both paths; the chip one / 0.946 |
| DMR Deviation | 1944 Hz | 1944, 1800, 2100, 1700, 2300 | the HR_C6000 I/Q pair, scaled from the calibration |
| Dbg Modem Path | MCU | Chip / MCU; mod builds with the chip flags only | M17 and YSF, switched outside TX |
| Dbg RX Inv VHF / UHF | Off / Off | On / Off | chip path RX, by the RX band |
| Dbg TX Invert | Off | On / Off | chip path symbols |
| Dbg RX Gain | x3 | x1 - x7 | `sample8k()` |
| Dbg Idle Syms | +1 -1 | +1, -1, +3 -3 | C6000 symbol TX idle and padding |
| Dbg Dibits | ETSI | Binary, Gray, Swapped | C6000 TX RAM packing |
| Dbg IRQ Timeout | 200 ms | 100, 400, 800 ms | symbol TX end and FM copy restart |

Questions that became settings: 1 (YSF deviation), 3 (FM copy polarity per
band), 4 (FM copy gain), and from M8 the dibit map and the idle pattern
(its radio check 9) and the 200 ms timeouts. Left as constants: the PA
interrupt (2) and the drain (idle, idle, end), RF's sequence, and the
block sizes, which are the chip's.

## Done

- `drivers: C6000 symbol TX`: a stop returns once the last symbol and the
  idle slot are sent (the spec; M8 returned at the last data half, one slot
  before air, so the radio would have cut the EOT frame). PA through a
  function the radio driver sets (`C6000symtx_setPaControl()`), called at
  the second timeslot and at the end; replaces `C6000symtx_paAllowed()`.
- `core: SymbolStream`: 4FSK symbols to `SINK_RTX` at 4800/s, halves of
  `CONFIG_SYMBOL_TX_HALF` (288 on the MD-UV3x0: two slots), started once
  both halves are filled so no idle half goes before the first symbols;
  `stop()` pads with idle and returns after the last symbol.
- `drivers: MD-UV3x0`: chip flags, block sizes, `CONFIG_CHIP_MODEM`; mod
  builds undefine the chip flags.
- `protocols: M17`, `protocols: YSF`: with the flag the modulator writes
  unshaped symbols to a `SymbolStream`; the demodulator takes 8 kHz
  baseband (`2 × CONFIG_BASEBAND_RX_HALF` = 512 samples) through
  `sample8k()`: each sample (× 3, saturating) and two zeros through
  `sample()`, whose 24 kHz RRC removes the images. No new filter.
- `test`: both demodulators receive every frame of a baseband low-passed to
  2.75 kHz and taken at 8 kHz (`tests/platform/FmCopy.cpp`).
- `drivers: C6000 ... counters` and `interfaces/chip_modem.h`: counters and
  state for the host link.
- `drivers: MD-UV3x0` radio driver: TX in a chip mode starts no analog path
  and skips the 50 ms carrier workaround; the PA follows the symbol driver
  only while armed (from `radio_enableTx()` to `radio_disableRtx()` or
  `radio_enableRx()`, under a mutex). Modulation pair: the DMR calibration
  (I to Mod2 0x45, Q to Mod1 0x46) scaled by target / 1944 Hz; M17 2400 Hz,
  YSF 2700 / 0.946 = 2854 Hz.
- `rtx`: no phase inversion on the chip path, TX or RX.
- Host link: command 0x65 (op STATUS, GET_DEVIATION, SET_DEVIATION) and
  event 0x4C, mask bit 0x80; `rtxctl.py c6000 status | monitor |
  deviation MODE [HZ|default]`; `MDUV380_HOSTLINK.md` with section 3.3a as
  in `471fc292`.

## Merge note: SOURCE_RTX chain on `mduv3x0p`

Checked 2026-12-24 against `mduv3x0p` at `dbfad516`. The merge put the
`SOURCE_RTX` entry of `audio_MDx.cpp` as `#if CONFIG_HRC6000_FMCOPY`
(FM copy router) `#elif CONFIG_RX_TAP_I2S` (M7 tap) `#else` ADC. These are
alternatives, not a chain: with FMCOPY on, the router sends every stream
that is not 8 kHz to its fallback, which is the **ADC**. On a stock radio
the ADC gets no RF audio, and `CONFIG_RX_TAP_I2S` is always on there, so
the data RX modes (POCSAG, APRS, RTTY at 24 kHz through the tap) would
lose their receive audio whenever M9's flags are on. Not right for M9.

Fix, for the merge of this branch (not possible here: the tap is not on
this branch): in `C6000_fmrx.cpp` the fallback driver is
`stm32_i2s_audio_driver` under `CONFIG_RX_TAP_I2S`, else
`stm32_adc_audio_driver`, and the FMCOPY device entry carries the
fallback's config (`(const void *) STM32_I2S_RX_TAP`, instance 0) under
the tap flag. 8 kHz stays the FM copy's; the tap's users ask 24 kHz, so
there is no clash. Later, the M7 tap's 8 to 24 kHz FIR could replace
`sample8k()`'s zero stuffing, or the reverse: two upsamplers for one job.

## Decisions

- Build-time selection with the spec's flags; the modes, the drivers and
  the block sizes follow from them in `hwconfig.h`. Runtime selection waits
  for the mod-build setting.
- Block sizes are the target's (`CONFIG_SYMBOL_TX_HALF`,
  `CONFIG_BASEBAND_RX_HALF`): the protocol code knows no chip.
- 8 kHz receive by zero stuffing into the existing 24 kHz chain, rather
  than 8 kHz demodulators or a separate resampler: the RRC is the
  interpolation filter, the correlator, clock recovery and deviation
  estimator stay as they are.
- PA by a callback rather than polling `paAllowed()`: the rtx thread is
  blocked in the stream while transmitting, and the audio thread knows the
  slot; the pins stay the radio driver's, which can always disarm.
- The 200 ms stall restart of the FM copy needs no guard: M17 (voice and
  packet) and YSF stop the receive stream before they transmit.
- After a symbol TX the FM copy is set up again by the next receive stream
  start (RF 10.6, 0x40 = 0xC3); `stopAnalogTx()` is skipped in the chip
  modes, as nothing started it.
- YSF deviation 2700 Hz by default, as our MCU-path `YSF::Modulator`, so
  both paths send the same; 1800 is variant 2 of the setting.
- Round 2: the path is chosen before `init()` of the modulators and
  demodulators; the OpMode disables and enables itself when the setting
  changes outside TX. On stock builds (`CONFIG_CHIP_MODEM_ONLY`) the
  threads force it to the chip, the menu entry is hidden.
- The deviation of the MCU path scales the RRC gain by setting / default:
  the analog chain after it is uncalibrated, so the default stays the
  reference.
- `chipModem_setDeviation()` is gone: the host link writes the settings,
  the radio driver reads them from `rtxStatus` like any configuration.

## Open questions

1. YSF deviation: the spec (`hrc6000-symbol-tx.md`) says "C4FM 1800 /
   0.946"; our `YSF::Modulator` sends 2700 Hz (MMDVM level ratio). Now a
   setting (default 2700, variant 1800): to settle on the radio.
2. Event mask bit: 3.3a allocates event codes but not `SET_EVENTS` mask
   bits; M9 took 0x80 (the others were 0x01-0x10). Please allocate it
   centrally.
3. FM copy polarity: assumed not inverted on either band (RF 10.6:
   positive is above the carrier). Now settings per band (Dbg RX Inv).
4. FM copy level against the ADC path: unknown counts per kHz. Now a
   setting (Dbg RX Gain, x3 default).
5. Microphone over I2S during symbol TX: 0x22 = 0x86 starts the chip's
   encoder with I2S; whether the mic samples keep flowing is not
   documented to us.
6. Mod1 above 0x65 is not checked by RF; YSF at 2854 Hz gives about 0x78
   for a calibrated 0x52.

## Radio and air checks (approval needed, none done)

All need the user's approval; nothing was flashed or transmitted. With
`CONFIG_M17_CHIP` and `CONFIG_YSF_CHIP`, into a dummy load:

1. M17 voice from the stock radio to a mod radio or hotspot, and back.
2. YSF DN to a Yaesu or MMDVM, and back (deviation: open question 1).
3. SDR: no carrier before the second timeslot, no tail after the idle slot;
   the EOT frame on air before the carrier drops.
4. Deviation and symbol rate (M17 2400 Hz outer, 4800 Bd), and
   `rtxctl.py c6000 deviation` values against the SDR.
5. txDisable or a mode change during TX: carrier off at once (disarm).
6. Long transmissions: `c6000 status` underruns stay 0 (mic clock against
   the chip's).
7. RX polarity on VHF and UHF and RX gain: try the Dbg settings.
10. Round 2: each setting variant on the SDR (deviation per mode, DMR
    included; idle pattern and dibits, which a wrong map shows as a
    scrambled constellation); on a mod radio with the flags, switching
    Dbg Modem Path while receiving and the MCU path unchanged with it off.
8. FM, DMR and the M17 SMS after M17/YSF sessions (close into our FM
   set-up).
9. The M8 checks of `docs/progress/m8-hrc6000.md`, which these cover in
   part (dibit mapping, EXTI pending bit, 0x22 = 0x06).
