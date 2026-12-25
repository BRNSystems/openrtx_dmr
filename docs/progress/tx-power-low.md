<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# TX Power Below 50 mW

Branch `tx-power-low`. Spec: [tx-power-low.md](../specs/tx-power-low.md).
Nothing flashed, nothing transmitted.

## Done
- Levels Min, 1, 5, 10, 25 mW appended to `enum tx_power_level`; the
  radio lists every level lowest first (`tx_power_level_next()`).
- APC of the new levels in `radio_UV3x0.cpp`; Low pwr trim setting
  (`tx_low_trim`, -8..+8).
- settings.ini names every power level; a test checks that every help
  choice list matches its setting's range.

## Radio checks (need approval: TX)
- Into a dummy load with a power meter, VHF and UHF: Min, 1, 5, 10,
  25, 50 mW; set Low pwr trim or report the readings.
