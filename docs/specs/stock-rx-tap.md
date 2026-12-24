<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Receive Audio on Stock Radios (I2S tap)

## Behaviour
On radios without the mod, the data modes that live in the voice band
(APRS 1200, RTTY, POCSAG 512/1200, CW) receive through the FM audio the
HR_C6000 sends to the MCU over I2S at 8 kHz. The same decoders as on the mod
are used, unchanged, at their 24 kHz rate. `CONFIG_DATA_RX` becomes
available on stock builds. DTMF has no decoder in the tree yet, and SSTV RX
is M10; both would use the same path.

## Interfaces
- `SOURCE_RTX` on stock builds maps to the existing `stm32_i2s` driver (RX
  direction), not the ADC. Its `inputDevices` entry passes
  `STM32_I2S_RX_TAP` as the driver config, the microphone entry
  `STM32_I2S_MIC` (`enum stm32I2sMode`, cast to `const void *` as the MDx
  ADC entries pass their channel).
- One owner of I2S3 at a time: the driver refuses a second start with
  `-EBUSY`; `audio_path` already keeps MIC→MCU and RTX→MCU apart, and the
  data modes release their RX path before they request the TX path.
- **Rate.** The stream sample rate picks an upsampling factor: 8 kHz is
  passed through as before (DMR microphone, unchanged), 24 kHz is the 8 kHz
  stream upsampled by 3; other rates fail with `-EINVAL`. The buffer size
  must be a multiple of 3 (of 6 in circular double mode). The DMA buffer
  holds a third of the samples.
- **Upsampler.** `core/interpolator.hpp`, a class template on the existing
  `Fir` class: each input sample becomes L outputs (zero stuffing, then the
  FIR at the output rate, gain L). The 8 to 24 kHz taps: 36, Hamming
  window, cutoff 4 kHz at 24 kHz (`scipy.signal.firwin(36, 4000,
  fs=24000, window='hamming') * 3`). Response: flat to 3 kHz (−0.1 dB),
  −1 dB at 3.4 kHz, −6 dB at 4 kHz, −38 dB at 5 kHz, −60 dB at 5.8 kHz.
  Cost: 36 multiply-adds per output sample, 0.9 M per second; 296 B of
  state, static in the driver, only when `CONFIG_RX_TAP_I2S` is set.
- POCSAG 2400 is refused for RX on stock (TX stays): the voice path cuts
  near 3 kHz and is de-emphasised, so 2400 baud NRZ is not expected to
  pass (not tried on the radio).
  The mode line keeps its "POCSAG RX/TX" placeholder.

## Hardware facts
- The chip clocks I2S3 (WS on PA15) in FM, and FM RX audio arrives on it
  at 8 kHz; one fork receives APRS AFSK and SSTV from it
  ([../hardware-facts.md](../hardware-facts.md) section 3): **verify on
  radio**. All data modes put the HR_C6000 in FM mode
  (`radio_UV3x0.cpp`, `radio_setOpmode()`); the tap writes no chip
  register. If the radio shows that the chip needs a register change to
  send RX audio over I2S, that value goes into hardware-facts first.
- Waiting for a WS edge needs a bounded wait, because the chip may not be
  clocking: the driver's existing 2 ms (3 tick) wait.
- The audio is de-emphasised and band-limited by the chip (FM voice path),
  not flat like the mod's discriminator.
- Samples: left channel of 16-bit Philips frames, as the microphone
  (`stm32_i2s.h`); that RX audio is on the left channel too is **verify on
  radio**.

## Edge cases
- TX in a data mode: the mode stops RX first (existing `stopRx()`), so the
  TX path never meets a running tap.
- No I2S clock (chip in another mode, or not sending in FM): start fails
  with `-ETIMEDOUT`, and for the next 1 s every tap start fails at once
  with the same error, so the rtx thread, which retries every 5 ms, spends
  at most 3 ms a second waiting. The microphone is not held back. The mode
  line keeps its "RX/TX" placeholder; a visible "RX unavailable" needs a
  status field in `rtxStatus_t` and waits for the radio check (if the chip
  always clocks in FM, it is never shown).

## Tests
Host: AFSK 1200 and RTTY generated at 8 kHz, through a first-order
de-emphasis model (750 us, the usual FM de-emphasis; a model, not a
measurement of this chip), upsampled with the interpolator and decoded by
the unchanged 24 kHz decoders. Radio: APRS packets from a second radio
decoded on a stock build (list in `docs/progress/m7-stock-rx-tap.md`).

## Isolation
`CONFIG_RX_TAP_I2S` in the MD-UV3x0 `hwconfig.h`, stock builds only; with
it, `CONFIG_DATA_RX` is set on stock too. Commits: core (interpolator),
test, driver (`stm32_i2s.cpp`), audio (`audio_MDx.cpp`), rtx (POCSAG 2400),
target (`hwconfig.h`). Decoders unchanged. The `_mod` images do not build
`stm32_i2s` into their input table and do not change.

## Open
- Does the chip send FM RX audio on I2S without a register change, at
  8 kHz, on the left channel (radio)?
- Audio level on I2S against the decoders' signal floors (AFSK floor
  1000 in Goertzel power) (radio).
- Is the tap still fed when the speaker path is closed or the volume is 0
  (radio)?
