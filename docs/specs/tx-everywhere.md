<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Transmitting from any screen

As delivered the radio transmits from its main screens only: in a menu the PTT
does nothing, and what the radio or the PC would send waits or fails. Two
settings lift this, each for one kind of transmission. Both are off as
delivered; without them nothing differs from before.

## Settings (Settings > Radio > TX & shift)
| Key | Menu | Values | Default |
|---|---|---|---|
| `tx_in_menus` | PTT in menus | Off, On | Off |
| `tx_own` | TX without PTT | Main screen, Any screen, Also when dark | Main screen |

- **PTT**: the key, the headset, the PTT of the PC or a script, VOX and the
  start by the sound of the PC. Always on the channel of the main screen.
- **Without PTT**: all else. Messages and commands of the user, the PC and
  scripts, acknowledgements, answers, network services, gateway, parrot,
  beacons, digipeater, files, mesh, remote status, games.

"Also when dark" lets the second kind through in standby too, whatever
`standby_tx` says; the PTT there still follows `standby_tx`. The radio is then
not silent in the dark. Neither setting switches a feature on: its own switch,
password, contacts, share of time and check of a busy channel stay.

## What is never overridden
A receive-only channel, `state.txDisable` (scope, scan, memory check), the
channel of a schedule (`state_listenOnly()`), the converter
(`converter_txBlocked()`), the limits of the band, a round of roaming, the
screen of the empty battery, and that only the gateway sends on the gateway's
channel (`pttLocked`).

## Screens
| Screen | PTT, with `tx_in_menus` | Without PTT, with `tx_own` |
|---|---|---|
| Menus, settings, tools, games, recorder, messages | transmits | sends |
| Macro menu | transmits, and it does not cut an over | sends |
| Typing a frequency | drops what was typed, goes to the main screen and transmits there: the number shown is not the channel in use | sends |
| Scope | no TX; the PTT leaves it for the main screen, as before | no |
| Fox hunt | transmits; the meter and the beeps pause | sends |
| Scan | runs on the main screens only; the PTT stops it, as before | not while it looks for a signal |
| SSTV mode | sends the picture from every screen, as before | as before |
| Texts of APRS, POCSAG, RTTY, CW | the PTT starts one on a main screen only, as before | sends |
| Roaming round | the PTT first goes back to the channel | no |
| Schedule's channel, converter, receive only | no | no |
| Backup and restore of the flash | no: the PTT starts the copy | sends |
| Empty battery | no | no |
| Keys locked, Lock PTT on | no | sends |
| PIN asked for | no | sends |

Whoever wants a radio with a PIN to stay quiet leaves `tx_own` as delivered.

A transmission goes on when the screen changes, unless the new one forbids it.
One the radio began does not become one of the PTT: when a recording ends with
the PTT held in a menu, no speech follows unless `tx_in_menus` is on.

## Showing it
The LED as ever. A screen other than the main ones shows "TX" in its top left
corner while the radio transmits, if one of the settings is on.

## Interfaces
- `state_txInhibits()` (`core/state.h`) computes all inhibits in one place, for
  the UI thread. `_ui_updateTxInhibit()` in `ui.c` decides by the screen:
  `state.uiTxDisable` as before, `pttInMenus` and `ownInMenus` what passes it.
- `rtx/rtx.h`: the bits `pttInMenus`, `ownInMenus` and `txOwnOnly` of the
  status, all 0 as delivered. A mode asks `rtx_txDisabled()` for the PTT,
  `rtx_ownTxDisabled()` for the rest, `rtx_replyDisabled()` for an answer and
  `rtx_overDisabled()` for speech that a menu opened meanwhile does not end.
  A new source of transmissions takes one of these, never the bits.
- `state_uiBlocksPtt()`, `state_uiBlocksOwn()` and `state_txAllowed()` for a
  refusal before the rtx thread is asked.
- `CONFIG_TX_IN_MENUS`: MD-UV3x0 and the emulator.

## Tests
`tests/unit/tx_everywhere.cpp`: the old formulas against the helpers; every
source x screen x setting x inhibit through the modes themselves (FM, M17,
APRS, SSTV, OOK, RTTY, POCSAG, CW); every screen; the gateway's channel; a
change of the screen during a transmission. DMR in `dmr_opmode.cpp`. System
Fusion has no such test.

On an MD-UV390 Plus in M17 with a menu open, 2026-12-31: each setting lets out its
own kind only, with both off nothing is sent. "Also when dark" was not tried.
