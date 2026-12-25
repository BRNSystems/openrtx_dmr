<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# TX Power Below 50 mW

Requested 2026-12-25 ("lower power levels"). Our own design: none of the
reference projects goes below 50 mW, and none of these values is measured.

## Levels

Five master levels are appended to `enum tx_power_level` (the value is
stored in the settings, so existing values keep their meaning). The radio
lists every level lowest first (`tx_power_level_next()`): Min, 1 mW, 5 mW,
10 mW, 25 mW, 50 mW ... 10 W, then Custom APC (Settings only; the macro
skips it).

| Level | Power control (APC) | Status |
|---|---|---|
| 50 mW | the 250 mW calibration point less 10 (existing) | estimate |
| 25 mW | 0.80 of the 50 mW APC, plus the trim | estimate, verify on radio |
| 10 mW | 0.60 of it, plus the trim | estimate, verify on radio |
| 5 mW | 0.45 of it, plus the trim | estimate, verify on radio |
| 1 mW | 0.20 of it, plus the trim | estimate, verify on radio |
| Min | 0: the PA keyed with its gate unbiased | leakage only, verify on radio |

Each level also caps the channel's power in mW, as the other levels do
(Min caps at 1 mW). Near its threshold the PA's output is far from linear
in the APC, so the fractions are only a starting point. A real "PA off"
(TX_PA_EN low) was not chosen: the PA is keyed in several places (FM,
pulse modes, the chip modem, DMR bursts), and APC 0 gives a similar
result without touching any of them.

## Trim

`txLowTrim` (settings.ini `tx_low_trim`, Settings > Radio > TX & shift >
Low pwr trim), -8 to +8 APC steps added to the four estimated levels,
default 0. Custom APC still sets any 12-bit DAC value directly.

## Measuring

Into a dummy load through an attenuator and a power meter (or a spectrum
analyser), on VHF and UHF, at each level from Min to 50 mW: note the
power, then set the trim so the levels land closest to their labels, or
report the readings so the fractions can be fixed. Transmitting needs the
user's approval.
