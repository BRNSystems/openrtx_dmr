<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Key lock

The side key (MONI) and 9, or an F1 key set to it, lock and unlock the keys of
the main screens; a padlock shows it. Settings > Security adds:

- **Auto key lock** (`auto_lock`: off, 10 s, 30 s, 1 min, 5 min; off by
  default): the keys lock this long after the last key or PTT. Only on the main
  screens, and not while something is typed. Receiving does not start the time
  again.
- **Lock PTT** (`lock_ptt`, off by default): while the keys are locked the radio
  does not transmit. It is the inhibit the menus use (`state.uiTxDisable`), so
  beacons, texts and answers wait or fail as they do there; `txDisable` is not
  touched. The setting `tx_own` lets through what no PTT starts
  ([tx-everywhere.md](tx-everywhere.md)). An over under way ends first: the lock does not come during a PTT.

The lock is not kept over a restart. It is one against pressed keys in a pocket,
not against people: see [pin-lock.md](pin-lock.md).

Tested in the emulator: locks after 10 s, again after unlocking and after an
over; with Lock PTT the PTT does nothing until the keys are unlocked.
