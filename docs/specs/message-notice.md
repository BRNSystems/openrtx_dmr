<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Notice of a message received

Every message that comes into the inbox from outside (text, page, call alert,
radio check, weather alert, call of a ship) is told on the screen:

- A box over the screen: sender and the start of the text, `2319998:
  Hello`. A text that names its sender, as a call alert does, stands alone.
  With more than one since the last key the count stands before it.
- `msg_notice`: Off, 10 s, **Until a key**. The key only closes the box.
- `msg_sound`: one tone of 1500 Hz, 200 ms. On.
- The screen wakes, but not with Blackout at Screen or All. Blackout All is
  silent too.
- With the PIN asked for nothing is shown, it comes after unlocking. The keys of
  the key lock close it.
- Not told: messages sent, old copies and those that cannot be decrypted.
- The messages are stored by the device thread, which hands the text over; the
  UI thread shows it. Nothing is transmitted.
