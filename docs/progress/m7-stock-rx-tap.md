<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M7 Stock RX Tap: Progress

Branch `m7-stock-rx-tap`, from `mduv3x0p-features` at `33f395c8`. Spec:
[../specs/stock-rx-tap.md](../specs/stock-rx-tap.md). Built, host tested,
**not run on a radio**.

## State
- [x] docs: spec completed (rates, upsampler, driver config, edge cases)
- [x] core: `core/interpolator.hpp`, integer factor upsampler on `Fir`
- [x] test: 8 kHz AFSK and RTTY through de-emphasis and the interpolator,
  decoded by the unchanged 24 kHz decoders (`ax25_modulator.cpp`,
  `rtty.cpp`)
- [x] drivers: `stm32_i2s` RX tap mode, ×3 upsampling, 1 s back-off after
  a start without clock
- [x] audio: `SOURCE_RTX` on I2S for stock MD-UV3x0
- [x] rtx: POCSAG 2400 RX refused on the tap
- [x] target: `CONFIG_RX_TAP_I2S` and `CONFIG_DATA_RX` on stock builds
- [ ] radio checks (below)

## Decisions
- Upsample in the driver, so the decoders and the OpModes keep 24 kHz and
  stay unchanged (the spec allowed a resampler or 8 kHz variants).
- No HR_C6000 register is written: our docs hold no value for routing RX
  audio to I2S, and all data modes already put the chip in FM mode.
- Mic or tap is chosen by the audio device config (`enum stm32I2sMode`),
  so the tap's back-off never holds back the DMR microphone.
- Tests added to the existing `ax25_modulator.cpp` and `rtty.cpp`, so that
  `meson.build` is not touched.
- No "RX unavailable" text: it would need an `rtxStatus_t` field; wait for
  the radio check.

## Size (`scripts/size_report.py --compare`, against `33f395c8`)
| Image | flash | smallram (CCM) |
|---|---|---|
| `openrtx_mduv3x0p` | 405 676 → 413 004 (+7 328 B) | 17 512 → 29 056 (+11 544 B) |
| `openrtx_mduv3x0p_mod` | +4 B, no symbol changed | +0 |

Of the stock CCM growth, 10 904 B is `aprsMode`: the AFSK decoder state
that `CONFIG_DATA_RX` puts inside the static `OpMode_APRS` (the mod build
has the same). The tap itself is 296 B (`upsample`) and ~300 B of code.
With the flag off the driver grows by 28 B. Heap while a tap runs: 1 280 B
DMA buffer (the OpMode's own 1 920 B buffer is unchanged). This is over the
plan's "1 KB + 1 KB" because of the existing decoder state, not the tap:
moving the APRS decoder to the heap (when RX starts) would bring it back,
but changes the mod build too, so it is left for its own change.

## Stack
`stm32i2s_data()` runs on the rtx thread (512 B): its frame grew from about
24 B to 56 B (9 registers, d8, 12 B). The data modes' rtx depth on paper is
already over 512 B on the mod (APRS 1 532 B, progress file "Open,
stacks"); with this change the stock build has the same exposure. Measure
with `rtxctl.py stacks` before using APRS RX on a stock build.

## Open questions
1. Does the HR_C6000 send FM RX audio on I2S in FM mode without a register
   change, at 8 kHz, on the left channel? If a register is needed, its
   value must come from a document into `docs/hardware-facts.md` first.
2. RX audio level on I2S against the decoders' signal floors.
3. Is the I2S stream still fed with the speaker path closed or volume 0?
4. Move the APRS decoder state to the heap (CCM, see Size)?
5. rtx thread stack with data RX (see Stack).

## Radio checks (none done; each needs the user's approval to flash)
Flash `openrtx_mduv3x0p` (stock image, Plus 10 W) on a stock radio, or on
the modded radio as the plan allows; the `_mod` image is unchanged.
1. APRS mode, receive only: a second radio sends APRS 1200 packets on the
   same frequency; packets appear in the APRS list. Try volume 0 and full.
2. RTTY 45.45 Bd 2125/2295 Hz from a second radio: text appears.
3. POCSAG 512 and 1200: pages decode; at 2400 nothing is attempted and TX
   still works.
4. CW (audio keying) from a second radio: text appears.
5. `rtxctl.py stacks` and `rtxctl.py memory` while APRS RX runs.
6. DMR voice TX after a data mode session: the microphone still works.
7. FM voice RX in a data mode still plays on the speaker while the tap runs.
8. If 1-4 show nothing: check for an I2S clock on PA15 in FM (scope), so
   the "no clock" case and the back-off can be confirmed.
