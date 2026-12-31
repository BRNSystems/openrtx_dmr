<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Lone worker timer

For somebody who works alone: a radio that no key is pressed on for a time asks
for one, warns, and then raises the alarm. Off as delivered. It is a help, not a
safety device: a radio that is off, empty or out of range tells nobody.

## Settings (Tools > More tools > Lone worker)
| Key | Menu | Values | Default |
|---|---|---|---|
| `lone_time` | Ask after | Off, 5, 10, 15, 30, 45 min, 1 h, 2 h | Off |
| `lone_answer` | Answer in | 30 s, 1, 2, 5 min | 1 min |
| `lone_alarm` | Alarm (TX) | Siren only, DMR emergency, APRS emergency | Siren only |

## Behaviour
1. **Wait**: any key, the knob and the PTT are signs of life and start the time
   again. Keys of the PC and of scripts come the same way and count too. With
   the volume knob at off, or in standby, the time stands at its start.
2. **Question**: the screen lights up, a box over it asks and counts down the
   time to answer, a beep comes every 5 s.
3. **Countdown**: 30 s on the whole screen with a beep each second. If something
   would be sent the title says so, and what would hinder it is shown.
4. **Alarm**: the siren sounds until Enter is pressed; no other key ends it.

The key that answers does nothing else. In the phases 2 and 3 any key will do.
The settings `blackout` "Dark screen" and "All" keep the screen dark; "All"
and the volume decide on the sound as for every beep.

## What the alarm sends
Nothing, unless `lone_alarm` was set. Then, on the channel in use only: the
radio does not change channel or mode by itself.
- **DMR**: the emergency of [dmr-calls.md](dmr-calls.md), as with its key
  action; `dmr_emergency` has to be on and a DMR ID set.
- **APRS**: the SOS beacon of [aprs-auto.md](aprs-auto.md), every minute.

The alarm leaves the menus for the main screen, where the radio may transmit.
Every TX inhibit holds: a receive-only channel, the limits of the band, a
schedule's channel, the PIN, the locked keys with Lock PTT. The screen of the
alarm says when it is not sent. If the cause ends while the alarm lasts, it is
sent then. Enter ends the DMR emergency or the SOS beacon that the alarm began.

## Interfaces
- `core/lone_worker.h`: the phases and times, no hardware, unit tested.
- `ui/default/ui_lone.c`: sound, screen and the request to send, UI thread.
- `CONFIG_LONE_WORKER`: MD-UV3x0 and the emulator.

## Open
Nothing on the air was tried. No alarm by M17, FM (MDC1200) or a message.
