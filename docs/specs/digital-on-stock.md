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
