<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Large main screen and boot screen

Two settings in Settings > Display. As delivered nothing changes.

## Home screen

`home_screen`, only on screens of 128 lines:

- **Normal** (default).
- **Frequency**: the frequency in digits 42 pixels high over the whole width,
  below it the mode, tone and signal. With a channel its number and name are
  above, and the digits 33 pixels high.
- **Channel**: the name of the channel in the largest font it fits in (16 pt
  down to 6 pt), its number above, frequency and mode below. On a VFO as
  Frequency.

The top bar, the meter, the TX status line and the keys are the same in all.
While the PTT is held the TX frequency is shown.

During a DMR, M17 or YSF call the usual call lines are shown, in 12 pt
instead of 8 pt, smaller when they do not fit.

The digits are drawn as seven segments (`ui_home.c`): the fonts are too wide
for nine characters at that height, and another font would take flash. The
lines are those of the usual screen: `ui_main.c` moves them in `layout` while
it draws, so what a mode shows needs no second version.

## Boot screen

`boot_screen`: **Logo** (default, with the callsign small) or **Callsign**:
the callsign large and the DMR ID below it, if set. The logo shows while no
callsign is set. It stays for a second, before the lock screen of a PIN.

## Checks

Emulator screenshots (2026-12-30): VFO and channels in each setting, light
theme, TX status line, an M17 call with a faked caller, both boot screens.
