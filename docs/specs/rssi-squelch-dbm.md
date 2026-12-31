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

- MONI with Up, Down, 7, 8 or the knob moves the squelch by 1, 3 or 6 dB
  (Settings > FM > Sql step, `sql_step`, default 1 dB). MONI + 7 or 8 held, or
  Settings > FM > Auto sql, sets it above the noise now on the channel. For two seconds after a change, the mode line of an FM channel shows
  `SQL -110dBm S3`; the voice prompt says "squelch" and the dBm value.
- On a radio with an absolute squelch knob (MD-3x0, not this target) the
  16 knob positions keep the old 0-15 meaning and are converted to dBm.
- The FM mode line shows the corrected RSSI, `-97dBm`, after the tone
  information. The meter bar under it keeps its S-unit scale.
- The squelch bar keeps its width over −127..−61 dBm, as the 0-15 bar did.

## Interfaces
- Settings (appended): squelch in dBm (int8, default −110 = old level 4),
  RSSI offset VHF and UHF (int8 each, −50..+50 dB, default 0). The fields
  exist on every target, so the settings layout does not depend on the
  build flag; only `CONFIG_RSSI_CAL` builds use them.
- rtxStatus (behind the flag): squelch in dBm, both offsets.
- `rtx_getRssi()` returns corrected dBm: the filtered chip reading plus the
  offset of the band of the RX frequency. `rtx_getRawRssi()` returns the
  filtered reading without it. The offset is applied in the generic rtx
  layer, once for every driver, not in `radio_UV3x0.cpp` (decision,
  2026-12-23: a cross-cutting correction belongs in the generic wrapper).
- Band of an offset: VHF below 300 MHz, UHF from 300 MHz. The radio's bands
  are 136-174 and 400-480 MHz; the datasheet's extra receive ranges
  (134-136, 200-260, 480-520 MHz) fall on the same sides.
- Host link: STATUS gets five bytes appended (raw RSSI i16, squelch dBm i8,
  offset VHF i8, offset UHF i8); `SET_RSSI_CAL` (0x0C: VHF i8, UHF i8,
  ERANGE beyond ±50) and `SET_SQUELCH` (0x0D: dBm i8, ERANGE outside
  −127..−61), both ENOTSUP without the flag. `rtxctl.py rssi-cal` sets the
  offsets or measures one against a known generator level; `rtxctl.py
  squelch` sets the squelch.
- Migration: at boot, a squelch outside −127..−61 (a settings block from
  before the field: erased flash reads −1) is replaced by what the old
  formula gave for the old 0-15 level, `-127 + level * 66 / 15`
  (`OpMode_FM.cpp`); an offset outside ±50 becomes 0.
- Module `core/rssi.c`: limits, migration, offset choice, S-unit text,
  squelch steps; no hardware access.

## Hardware facts
- Chip reading: reg 0x1B bits 15:8 − 137 (`AT1846S.h` `readRSSI()`, OpenRTX
  upstream, not from a datasheet here); the low byte of 0x1B is not used.
- The rtx thread filters RSSI at 33 Hz with a 60 ms time constant and skips a
  sample after reconfiguration (`rtx.cpp`).
- The offset values are not known: each radio is measured (radio checks).

## Edge cases
Reading taken right after a retune is full scale (existing workaround);
the squelch opens 1 to 4 dB above its level and closes as much below it (Settings > FM > Sql hyst.,
`sql_hysteresis`, default 1 dB).

S-units: S9 = −73 dBm, 6 dB per S-unit below, as OpenRTX's
`rssiToSlevel()` and the 0-15 squelch default ("4 = S3") already use, so
the meter and the squelch text agree. Note: IARU Region 1 Technical
Recommendation R.1 puts S9 at −73 dBm (50 µV) only below 30 MHz and at
−93 dBm (5 µV) above; the earlier text of this spec quoted 50 µV for
VHF/UHF. The S-meter follows Settings > Display > S-meter S9 (`smeter_scale`):
−73 dBm (default) or −93 dBm.

## Tests
Host (`tests/unit/rssi.cpp`): dBm to S-unit text; migration of old levels
0, 4 and 15 and of an erased field; offset choice per band; squelch step
clamping; scripts tests for the new rtxctl commands. Radio: signal
generator at −120/−100/−80 dBm on both bands, offsets set, squelch opens
within 2 dB of its setting. This also settles the user's "squelch always
open" report.

## Isolation
`CONFIG_RSSI_CAL` (MD-UV3x0 and the Linux emulator); module `core/rssi.c`;
commits: core (module, settings, rtx), ui, host link, scripts, docs.

## Open
- Whether the low byte of 0x1B (noise) helps the squelch: not used until a
  datasheet describes it.
