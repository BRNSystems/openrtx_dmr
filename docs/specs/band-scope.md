<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Band Scope and Waterfall

## Behaviour
A screen that shows signal level against frequency around the VFO: N bins
(32 to 128) at a chosen span (step × N), redrawn after each sweep. Peak hold
per bin with slow decay; a marker on the strongest bin; a key re-centres the
VFO on it (rounded to the step); optional waterfall rows under the bars. A
key stops the sweep and listens on the marker (FM audio). No TX while the
scope runs; PTT leaves the scope.

## Interfaces
- An OpMode `OPMODE_SCOPE` in the rtx thread owns the sweep: retune, wait,
  read RSSI, next bin; results in a heap buffer read by the UI through
  rtxStatus (pointer to an immutable copy per sweep).
- UI file `ui_scope.c`; settings (appended): span, bins, waterfall on/off.

## Hardware facts
- Per-bin cost: an AT1846S frequency write and an RSSI read over bit-banged
  I2C plus settle; the reference reports 4 ms per step (PH README) and runs
  its sweep with interrupts masked and a bounded busy time (PH
  `spectrum.c:1-17`). We do not mask interrupts: a bin per rtx tick is too
  slow (30 ms), so the OpMode sweeps K bins per update with a time cap of
  5 ms (**estimate**, to be measured).
- First RSSI after a retune is full scale (`rtx.cpp`): discard it.

## Edge cases
Span crossing a band edge (bins outside are blank); scope entered from DMR
(the HR_C6000 back to FM first); battery-low TX lockout irrelevant (RX only).

## Tests
Host: bin arithmetic, peak decay, marker, re-centre rounding. Radio:
signal generator at a known offset shows at the right bin; sweep time per
bin measured and recorded in `hardware-facts.md`.

## Isolation
`CONFIG_BAND_SCOPE`; `rtx/OpMode_Scope.cpp`, `ui_scope.c`.
