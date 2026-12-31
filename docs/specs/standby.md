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
  answers, scripts. A setting allows everything or answers alone (below).
  Standby only ever adds to
  `state.txDisable`; it never clears it, nor the receive-only flag.
- Leaving: the knob turned on brings back the screen, sound and keys as they
  were, at once. A message or call received meanwhile is shown.
- Five minutes before the time limit a line goes into the text log, and
  scripts get an event.
- The end: after the time limit the radio saves what it has to and powers
  down, as with the knob today. Switching it on needs the knob, as ever.

## Settings (Settings > Security)
| Key | Menu | Values | Default |
|---|---|---|---|
| `standby` | Knob off | Power off, Stay on | Power off |
| `standby_time` | Stay on for | 1, 4, 12, 24 h | 4 h |
| `standby_tx` | Stay on, TX | Off, On, Answers | Off |
| `standby_start` | When dark, do | Nothing, Scan, Dual watch, Script | Nothing |
| `standby_pin` | PIN after dark | Off, On | Off |

"Answers" sends only what replies to something received: acknowledgements of
texts and confirmed data, answers to pings, radio checks and call alerts, and
the receiving side of a file transfer, each if its own setting allows it. PTT,
beacons, scripts, mesh relays, the PC and own messages stay blocked. The bit
`txRepliesOnly` of the rtx status counts as a TX inhibit everywhere, except in
`rtx_replyDisabled()`, which answers ask instead; `txDisable` blocks these too.
The setting `tx_own`, "Also when dark", lets everything but the PTT through
whatever is chosen here ([tx-everywhere.md](tx-everywhere.md)).

"When dark, do" starts something on entering and ends it on leaving:
- Scan: memories or VFO, as the screen shows. A scan already running goes on
  and is not ended.
- Dual watch: as if switched on, its setting is not changed.
- Both need a main screen: with a menu or tool left open nothing starts.
- Script: `/scripts/dark.rtx`, from any screen. One that is missing is
  noted in the log.

"PIN after dark" asks for the power-on PIN on leaving, with TX off until it is
right. Without a PIN it does nothing. Both settings also apply to the radio
going dark with the knob on.

Scripts get the event `standby` with the value 1 on entering, 0 on leaving, and
2 when the time limit is near (docs/specs/automation.md).

## Dark with the knob on
Settings > Security > Blackout: "Everything", for a radio that works unseen, as
a server or a recorder. 30 s after the last key or transmission it enters the
same standby: dark, silent, keys ignored; what may be transmitted and the low
power watch "When dark" apply. There is no time limit, as the battery is
measured with the knob on. After power-on it goes dark again by itself.
- Holding the menu key 2 s lights it up. So does turning the knob off and on,
  if "Knob off" is "Stay on".
- With `settings.ini` or the host link: `ui.blackout=3`.
- Keys sent by the PC or a script still work.
- It does not matter which screen was left open: menus block transmitting only
  while the radio is lit. Locked keys with "Lock PTT" and the PIN still do.

## Low power watch
Setting "Battery save": Off (default), When dark (standby), Always. The receiver chip is
switched off between short looks at the channel.
- After 5 s of quiet it sleeps 0.2, 0.5, 1 or 2 s ("Off time"), then receives
  for 90 ms. The first 30 ms do not count: the receiver settles.
- A signal above the squelch keeps it awake until 5 s after the last one. So
  do the PTT, a transmission, a waiting message, and a change of the frequency
  or mode; scan and dual watch therefore never let it sleep.
- FM, M17, DMR, System Fusion, POCSAG, APRS and RTTY. The other modes hear
  signals under the squelch, or draw them, and stay awake. So does the radio
  with VOX or with automatic transmission of the PC's sound.
- Lost: the start of a call, up to the off time and a look; a message shorter
  than that; signals under the squelch.
- Heard on a MD-UV390 Plus (433.5 MHz, one call per case, seconds logged):

  | Call | Off | 0.2 s | 2 s |
  |---|---|---|---|
  | FM | 4.8 | 4.7 | 3.7 |
  | M17 | 2.4 | 2.4 | 1.9 |
  | DMR | 1.7 | 1.0 | lost |
  | System Fusion | 1.7 | 1.6 | 0.8, no destination |
- The processor and the display are not touched: only the receiver sleeps.

| Key | Menu | Values | Default |
|---|---|---|---|
| `rx_save` | Battery save | Off, When dark, Always | Off |
| `rx_save_sleep` | Off time | 0.2, 0.5, 1, 2 s | 0.2 s |

`core/rx_watch.h` decides, without hardware, unit tested; `rtx_task()` switches
the receiver. `CONFIG_RX_SAVE`: MD-UV3x0 and the emulator.

## Interfaces
- `core/standby.h`: the knob watch and the time limit, no hardware, unit
  tested. The main loop feeds it a reading every 5 ms; 20 in a row count.
- `state.standby`: read by the UI (screen, keys) and for the rtx
  configuration (`txDisable`, `ledsOff`).
- `audioPath_muteSpeaker()`: silences the speaker, the audio paths stay, so
  recordings go on.
- Trace: `knob: step N` (1 enter, 2 leave, 3 power down, 4 notice).
- `ui_standby.c`: what is started and ended.
- `CONFIG_STANDBY`: MD-UV3x0 and the emulator.

## Later
- What the low power watch saves: to be measured with an ammeter.
