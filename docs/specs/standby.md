<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Standby: on with the knob off

Off by default. The radio normally powers down when the volume knob is turned
off; with standby chosen it goes dark and silent instead and keeps working.

## What the hardware allows
The firmware holds the supply through PWR_SW and learns of the knob only
because the battery reading falls to 0 V (`platform_pwrButtonStatus()`). It
may therefore stay on. Two consequences:
- The battery voltage is unknown in standby, so nothing warns of an empty
  battery: standby ends by time.
- Not verified: whether the receiver and the flash keep their full supply
  with the knob off. To be tried by hand before anything else is built.

## Behaviour
- Entering: the readings that power the radio off today start standby. The
  screen, its backlight, the key light and the LEDs go dark, the speaker is
  muted, beeps and voice prompts are silent, the keys and the PTT are ignored.
- What was running goes on: receiving, scan, dual watch, recording, the log,
  scripts, GPS, each as its own settings say.
- Transmitting is off, whoever asks for it: PTT, host link, beacons, automatic
  answers, scripts. A setting allows it. Standby only ever adds to
  `state.txDisable`; it never clears it, nor the receive-only flag.
- Leaving: the knob turned on brings back the screen, sound and keys as they
  were, at once. A message or call received meanwhile is shown.
- The end: after the time limit the radio saves what it has to and powers
  down, as with the knob today. Switching it on needs the knob, as ever.
- The PIN, if set, is asked again on leaving.

## Settings (Settings > Radio > Standby)
| Key | Values | Default |
|---|---|---|
| `standby` | Off, On, Low power | Off |
| `standby_time` | 1, 4, 12, 24 h | 4 h |
| `standby_tx` | Off, On | Off |
| `standby_watch` | As left, Scan, Dual watch | As left |

Low power receives part of the time: the receiver sleeps between short looks
at the channel. The start of a call may be lost. What it saves is to be
measured before the times are fixed.

## Interfaces
- `core/standby.h`: the states and the time limit, no hardware, unit tested.
- Events for scripts: knob off, knob on, standby about to end.
- Host link: the settings by their keys; the status tells standby.
