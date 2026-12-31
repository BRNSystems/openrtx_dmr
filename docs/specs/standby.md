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
  with the knob off. To be tried by hand with this first version.

## Behaviour
- Entering: the readings that power the radio off today start standby. The
  backlight and the LEDs go dark, the speaker is muted, beeps and voice
  prompts included, the keys are ignored. An over in progress ends.
- What was running goes on: receiving, scan, dual watch, recording, the log,
  scripts, GPS, each as its own settings say.
- Transmitting is off, whoever asks for it: PTT, host link, beacons, automatic
  answers, scripts. A setting allows it. Standby only ever adds to
  `state.txDisable`; it never clears it, nor the receive-only flag.
- Leaving: the knob turned on brings back the screen, sound and keys as they
  were, at once. A message or call received meanwhile is shown.
- The end: after the time limit the radio saves what it has to and powers
  down, as with the knob today. Switching it on needs the knob, as ever.

## Settings (Settings > Security)
| Key | Menu | Values | Default |
|---|---|---|---|
| `standby` | Knob off | Power off, Stay on | Power off |
| `standby_time` | Stay on for | 1, 4, 12, 24 h | 4 h |
| `standby_tx` | Stay on, TX | Off, On | Off |

## Interfaces
- `core/standby.h`: the knob watch and the time limit, no hardware, unit
  tested. The main loop feeds it a reading every 5 ms; 20 in a row count.
- `state.standby`: read by the UI (screen, keys) and for the rtx
  configuration (`txDisable`, `ledsOff`).
- `audioPath_muteSpeaker()`: silences the speaker, the audio paths stay, so
  recordings go on.
- Trace: `knob: step N` (1 enter, 2 leave, 3 power down).
- `CONFIG_STANDBY`: MD-UV3x0 and the emulator.

## Later
- Low power: the receiver sleeps between short looks at the channel. The start
  of a call may be lost. What it saves is to be measured first.
- What to do on entering: as left, scan, dual watch, run a script; events for
  scripts (knob off, knob on, standby about to end).
- The PIN asked again on leaving.
