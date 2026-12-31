<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Power-on PIN

## Behaviour
- Settings > Security > PIN holds a code of 4 to 8 digits, typed on the
  keypad; an empty entry (Enter with nothing typed) turns the lock off.
  The page shows the PIN as asterisks, and OFF when there is none.
- With a PIN set, the radio starts on a lock screen: "Enter PIN", one
  asterisk per digit typed. Enter checks it, the arrows delete a digit.
  A wrong PIN clears the entry and shows "Wrong PIN". The right one opens
  the screen the radio would have started on.
- While locked, the radio receives as configured but does not transmit:
  the UI's TX inhibit is on from power-on. Only what no PTT starts passes it,
  if the user chose so ([tx-everywhere.md](tx-everywhere.md)). MONI macros, help pages and
  every other key are ignored. A low-battery screen still shows; the lock
  screen comes back once it is dismissed.

## What it is not
A lock against casual use, not security. The PIN is a setting, so it is
in `settings.ini` on the USB file share, and the host link (`rtxctl
config set pin ""`) clears it: that is the way back from a forgotten PIN.

## Interfaces
- Setting `pin` (SECTION_UI), `char pin[9]` appended to `settings_t`;
  a SETTING_DIGITS string.
- UI: screen SETTINGS_SECURITY (a settings list), and the lock handled in
  `ui.c` ahead of the screen switch and drawn over any screen.
