<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# RSSI in dBm and Squelch in dBm

## Behaviour
The S-meter and the squelch use one scale, dBm at the antenna. The squelch
level is set in dBm (−127 to −61, 1 dB steps, shown as dBm and S-units); the
meter shows dBm and S-units. A per-band offset corrects the chip reading;
it is set over the host link from a measurement against a signal generator.

## Interfaces
- Settings (appended): squelch in dBm (int8), RSSI offset VHF and UHF
  (int8 each).
- `rtx_getRssi()` returns corrected dBm; host link status reports raw and
  corrected values.
- Migration: an old 0-15 squelch level maps to the dBm the old formula gave
  (`OpMode_FM.cpp:83`).

## Hardware facts
- Chip reading: reg 0x1B bits 15:8 − 137 (`AT1846S.h:221-225`); low byte
  is a noise figure (RF `at1846s.c` `at1846s_read_signal()`, verify).
- The rtx thread filters RSSI at 33 Hz with a 60 ms time constant and skips a
  sample after reconfiguration (`rtx.cpp`).

## Edge cases
Reading taken right after a retune is full scale (existing workaround);
squelch hysteresis stays 2 dB; S9 = −73 dBm on VHF and UHF (IARU, 50 µV).

## Tests
Host: dBm to S-unit conversion; migration of old levels. Radio: signal
generator at −120/−100/−80 dBm on both bands, offsets set, squelch opens
within 2 dB of its setting. This also settles the user's "squelch always
open" report.

## Isolation
`CONFIG_RSSI_CAL`; module `core/rssi.c`; commits: core, drivers (offset
applied in `radio_UV3x0.cpp`), ui, host link, docs.
