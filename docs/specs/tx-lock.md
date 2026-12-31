<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Receive-only lock

One switch for a radio that must not transmit: lent to somebody without a
licence, taken where no radio may send, or on the bench without an antenna.

## Behaviour
Settings > Security > **Receive only** (`tx_lock`), off as delivered. While it
is on nothing is transmitted: PTT of the key, the headset, the PC and the VOX,
messages, acknowledgements, beacons, relays, files, scripts, the network.

- It is one more inhibit in `state_txInhibits()`, on every channel, and ends
  up in `txDisable`, which every mode and `radio_enableTx()` obey. It takes no
  other inhibit away. A transmission under way ends when it is switched on.
- With the PTT pressed the screen says where it is switched off.
- Who asks before sending is told that the radio only receives.

## Switching it off
By the keys of the radio only, on the page itself or by the entry's shortcut:

| Way | |
|---|---|
| `rtxctl.py config set`, web page, script, profile | may switch it on, is refused to switch it off (-EPERM) |
| `settings.ini` written by the PC | the line is skipped, the radio writes the file again with the lock |
| Keys sent by the PC or a web page | the entry does not move for 10 s after the last one |
| Reset of the settings | keeps it |

What is not covered: whoever holds the radio. Taking the battery out just after
writing the file on the PC, or another firmware, gets around it. The PIN is
the lock against people.

## Interfaces
- `settings_setNumber()` refuses 0 while it is set; `settings_liftTxLock()`
  for the UI; `hostlink_keysActive()`; `state_rxOnly()` for early refusals.
- `CONFIG_TX_LOCK`: MD-UV3x0 and the emulator.

## Tests
`tests/unit/tx_everywhere.cpp`: every source on every screen with the lock on;
all the ways of switching it off.
