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

## Direction by ear
`fox_ear` (Settings > Scope & Fox > Fox direction, key 2 on the screen, off by
default). The beeps spread some 80 dB over two octaves: a dB is 15 Hz, too
little to find the direction of an antenna, or the shadow of the body, by
turning. With it there is a tone without pauses, 8 pitches a second, each from
the mean level since the last one. The pitch range is spread over the weakest
and the strongest level of the last seconds, at least 6 dB: the range closes in to
half within some 11 s and gives way to any level outside. Below the squelch there is
silence, and the range stays. Enter or 0 starts the range again.

The radio has no antenna of its own that tells a direction: it needs a
directional one, or the body as a shield.

## Tests
Host: pitch mapping, the range of the direction tone. Radio: walk test.

## Isolation
`CONFIG_FOX_HUNT`; `ui_foxhunt.c`.
