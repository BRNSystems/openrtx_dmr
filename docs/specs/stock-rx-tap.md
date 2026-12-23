<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Receive Audio on Stock Radios (I2S tap)

## Behaviour
On radios without the mod, the data modes that live in the voice band
(APRS 1200, RTTY, POCSAG 512/1200, CW, DTMF, SSTV) receive through the FM
audio the HR_C6000 sends to the MCU over I2S at 8 kHz. The same decoders as
on the mod are used. `CONFIG_DATA_RX` becomes available on stock builds.

## Interfaces
- `SOURCE_RTX` on stock builds maps to the existing `stm32_i2s` driver (RX
  direction), not the ADC. One owner of I2S3 at a time: mic, DMR vocoder
  PCM or the RX tap, through `audio_path` priorities.
- Decoders that expect 24 kHz get an 8 kHz variant or a resampler; POCSAG
  2400 and anything above 3 kHz is not offered on stock.

## Hardware facts
- The chip clocks I2S3 (WS on PA15) in FM; one fork receives APRS AFSK and
  SSTV from it (rt3s `i2s.c:133-184`, `aprsRx.c:5`, `sstvRx.h:2`): **verify
  on radio**. Waiting for a WS edge needs a bounded wait, because the chip may
  not be clocking (rt3s `i2s.c` "NO_CLOCK" status).
- The audio is de-emphasised and band-limited by the chip (FM voice path),
  not flat like the mod's discriminator.

## Edge cases
DMR or a beep takes I2S: the tap stops and restarts after; no I2S clock
(chip in another mode): report "RX unavailable".

## Tests
Host: decoders at 8 kHz with recorded de-emphasised audio. Radio: APRS
packets from a second radio decoded on a stock build.

## Isolation
`CONFIG_RX_TAP_I2S`; driver changes in `stm32_i2s.cpp` and
`audio_MDx.cpp`; decoders unchanged.
