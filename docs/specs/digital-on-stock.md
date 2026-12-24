<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M17 and System Fusion on Stock Radios

## Behaviour
On `openrtx_mduv3x0p` (no mod), M17 and YSF appear in the mode cycle. TX: mic
over I2S (as DMR does today), symbols through
[hrc6000-symbol-tx.md](hrc6000-symbol-tx.md). RX: baseband from
[hrc6000-fm-copy.md](hrc6000-fm-copy.md). On the mod build the user picks the
chip path or the analog path (a setting).

## Interfaces
`OpMode_M17` and `OpMode_YSF` request `SINK_RTX` / `SOURCE_RTX` as today;
`audio_MDx.cpp` picks the driver by build and setting. The modulator and
demodulator classes get symbol-rate (not sample) variants where needed.

## Hardware facts
DB2OE measured EVM 6 % → 4 % with the chip modem on M17 (README); RF
transmits C4FM with the /0.946 correction (modem 10.3).

## Edge cases
Mic over I2S and DMR vocoder PCM share I2S3: one at a time.

## Tests
Radio: M17 voice both ways with a mod radio or hotspot; YSF DN with a Yaesu
or MMDVM.

## Isolation
`CONFIG_M17_CHIP`, `CONFIG_YSF_CHIP`; commits per layer.

## Design (implementation session, 2026-12-24)
- Build-time choice: `CONFIG_M17_CHIP` / `CONFIG_YSF_CHIP` in the
  MD-UV3x0 `hwconfig.h` (or `-D`) define the modes, the M8 drivers and the
  block sizes `CONFIG_SYMBOL_TX_HALF` (288) and `CONFIG_BASEBAND_RX_HALF`
  (256). The mod builds undefine them; the mod-build setting is not done.
- TX: the modulators write unshaped symbols to `core/SymbolStream`, which
  starts the stream once both halves are filled and returns from `stop()`
  after the last symbol.
- RX: 8 kHz into the existing 24 kHz demodulators by `sample8k()`: zero
  stuffing by 3, the RRC removes the images.
- No phase inversion on the chip path. Deviation: the DMR pair scaled
  from 1944 Hz to 2400 Hz (M17) and 2700 / 0.946 Hz (YSF, as our MCU
  path; the 1800 Hz above is an open question).
- Host link: 0x65 (status, deviation get and set), event 0x4C.
- Progress, questions and radio checks:
  `docs/progress/m9-digital-on-stock.md`.

## Settings (implementation session, round 2, 2026-12-24)

The path of the mod builds is the debug setting "Dbg Modem Path" (MCU by
default) when they are built with the chip flags; the modulators and
demodulators take the path before `init()`, and the OpMode re-enables
itself on a change outside TX. The deviation of each mode (M17 2400, YSF
2700, DMR 1944 Hz by default) is a setting on both paths. The values this
spec leaves to the radio are debug settings with the spec's value as
default: RX inversion per band, RX gain of the 8 kHz input, idle symbols,
dibit map and interrupt timeout. Details in
`docs/progress/m9-digital-on-stock.md`.
