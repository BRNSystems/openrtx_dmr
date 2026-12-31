<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Blackout

## Behaviour
- Settings > Security > Blackout: Off, LEDs, LEDs and screen,
  Everything.
- LEDs: the green and red LEDs stay dark in every mode, in RX and TX.
  Choosing it turns a lit LED off at once (on the next rtx
  reconfiguration, which the menu change triggers).
- LEDs and screen: as LEDs, and receiving or transmitting no longer wakes
  the backlight or holds it on. Keys and the volume knob still wake it,
  and the standby timeout runs during RX and TX as it does when idle.
- Everything: the radio goes dark and silent by itself, see
  [standby.md](standby.md).
- Off: as before.
- No key or MONI action: every MONI digit and all F1 action values are
  taken. The host link sets it as any setting (`rtxctl config set
  ui.blackout=2`).

## Interfaces
- Setting `blackout` (SECTION_UI), enum blackout in core/settings.h, 2 bits
  in a byte appended to `settings_t` after `pin`.
- rtxStatus_t `ledsOff`, from a padding bit; threads.c sets it from the
  setting. OpModes call `rtx_ledOn()` / `rtx_ledOff()` instead of the
  platform functions; `rtx_ledOn()` does nothing while `ledsOff` is set.
- ui.c: the RX/TX standby exit is skipped with BLACKOUT_SCREEN.

## Targets
The Security page exists where CONFIG_PIN_LOCK is set (MD-UV3x0). On other
targets the setting is reachable over the host link and `settings.ini`.

## Test
- Emulator: Settings > Security shows Blackout with the three values.
- Radio: LEDs: FM with an open squelch, no green LED; key PTT on the ISM
  test channel (needs TX approval), no red LED. LEDs and screen: wait for
  the backlight to go out, open the squelch, it stays out.
