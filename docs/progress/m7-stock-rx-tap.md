<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M7 Stock RX Tap: Progress

Branch `m7-stock-rx-tap`, from `mduv3x0p-features` at `33f395c8`. Spec:
[../specs/stock-rx-tap.md](../specs/stock-rx-tap.md).

## State
- [x] docs: spec completed (rates, upsampler, driver config, edge cases)
- [ ] core: interpolator
- [ ] test: 8 kHz AFSK and RTTY through de-emphasis and the interpolator
- [ ] drivers: `stm32_i2s` RX tap mode and ×3 upsampling
- [ ] audio: `SOURCE_RTX` on I2S for stock MD-UV3x0
- [ ] rtx: POCSAG 2400 RX refused on the tap
- [ ] target: `CONFIG_RX_TAP_I2S` and `CONFIG_DATA_RX` on stock builds

## Decisions
- Upsample in the driver, so the decoders and the OpModes keep 24 kHz and
  stay unchanged (the spec allowed a resampler or 8 kHz variants).
- No HR_C6000 register is written: our docs hold no value for routing RX
  audio to I2S, and all data modes already put the chip in FM mode.
- Tests added to the existing `ax25_modulator.cpp` and `rtty.cpp`, so that
  `meson.build` is not touched.

## Open questions
See the spec's Open section.

## Radio checks
None done; see the list in the spec's Open section.
