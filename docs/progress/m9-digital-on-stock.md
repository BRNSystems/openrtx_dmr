<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M9: M17 and System Fusion on Stock Radios

Branch `m9-digital-on-stock`, from `m8-hrc6000` at `679dce02`. Spec:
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
`CONFIG_CHIP_MODEM`. The mod builds ignore them.

Size (`arm-miosix-eabi-size`, text / data / bss, against `679dce02`):
- Flags off: `openrtx_mduv3x0p` 403824 / 1968 / 56544, +8 B text (the
  host link's ENOTSUP case); `_mod` +32 B text.
- Flags on (`-DCONFIG_M17_CHIP -DCONFIG_YSF_CHIP`), `openrtx_mduv3x0p`:
  433308 / 2040 / 62656, +29492 B text, +72 B data, +6112 B bss: mostly the
  M17 and YSF modes themselves (codec, OpModes, `rtx` state) now built on
  the stock target; the M9 code alone (to `bf115e26`) is +3700 B text.
- `scripts/size_report.py` passes on all four images (its baseline
  `b8a04969` predates M8, so its change column is not M9's).
- Every commit built (`openrtx_linux`, `_mduv3x0p`, `_mod`, flags off and
  on), log of sizes per commit in the session notes.

Tests: `meson test` 39/39 (new cases inside the M17 demodulator and YSF
modem tests), `scripts/test_rtxctl.py` 19/19, `scripts/test_size_report.py`;
every commit builds `openrtx_linux`, `openrtx_mduv3x0p` and `_mod`, flags
off and on. Host link checked on the emulator: `rtxctl.py c6000 status`
answers ENOTSUP there, as on any build without the flags.

## In progress

Nothing: M9 is complete up to the radio checks and the open questions.

## Next step

The radio checks below (approval needed). Then the mod-build setting
(chip path or analog path, spec "Behaviour"), not done: it needs a
`settings_t` field at the end, a menu entry with strings in every language
table, the routers of `audio_MDx.cpp` on the mod builds and a runtime
choice in the modulators and demodulators, which now choose at build time.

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
  in `dc8552df`.

## Merge note: SOURCE_RTX chain on `mduv3x0p`

Checked 2026-12-24 against `mduv3x0p` at `75c1c0f0`. The merge put the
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
- YSF deviation 2700 Hz, as our MCU-path `YSF::Modulator`, so both paths
  send the same; see open question 1.
- Host link deviation set holds until restart (not a setting yet).

## Open questions

1. YSF deviation: the spec (`hrc6000-symbol-tx.md`) says "C4FM 1800 /
   0.946"; our `YSF::Modulator` sends 2700 Hz (MMDVM level ratio). The chip
   path uses 2700 / 0.946 for now; which is right? `rtxctl.py c6000
   deviation ysf 1800` tries the other on the radio.
2. Event mask bit: 3.3a allocates event codes but not `SET_EVENTS` mask
   bits; M9 took 0x80 (the others were 0x01-0x10). Please allocate it
   centrally.
3. FM copy polarity: assumed not inverted on either band (RF 10.6:
   positive is above the carrier). DB2OE notes an inversion by first LO
   side; verify per band.
4. FM copy level against the ADC path: unknown counts per kHz; the × 3 of
   `sample8k()` saturates at full scale.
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
7. RX polarity on VHF and UHF (open question 3), and level (question 4).
8. FM, DMR and the M17 SMS after M17/YSF sessions (close into our FM
   set-up).
9. The M8 checks of `docs/progress/m8-hrc6000.md`, which these cover in
   part (dibit mapping, EXTI pending bit, 0x22 = 0x06).
