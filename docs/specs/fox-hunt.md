<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Fox Hunt

## Behaviour
On the RSSI screen, a short beep every 0.6 s whose pitch rises with the
signal (low at the squelch level, high near full scale); a "Max" readout
that holds the strongest level so far and resets on a key; with a GPS fix,
the position of the maximum and the distance and bearing to it.

## Interfaces
UI only, on `rtx_getRssi()` (corrected dBm, [rssi-squelch-dbm.md](rssi-squelch-dbm.md))
and the beep (`platform_beepStart`). Settings: pitch range, on/off.

## Hardware facts
Behaviour from RT3S README "Fox-hunt mode". The AT1846S AGC compresses
strong signals; an attenuator note goes in the user doc.

## Edge cases
No GPS; signal above full scale; beep during voice prompts (skip).

## Tests
Host: pitch mapping. Radio: walk test.

## Isolation
`CONFIG_FOX_HUNT`; `ui_foxhunt.c`.
