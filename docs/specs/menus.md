<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Menu layout

The default UI's menus, tidied (user, 2026-12-24: "make the menu system
make more sense", "make the usb mass storage less hidden").

## Behaviour

- **Menu:** Banks, Channels, Contacts, GPS, Scope, Fox hunt, Last heard,
  Files, **USB Files** (MTP builds), **USB Network**, Tools, Settings, Info, About. USB Files
  opens the same screen as Settings > Radio > USB & screen > USB Files, and
  Esc goes back to the entry it was opened from.
- **Settings:** Display, Time & Date, GPS, Radio, then the voice modes FM,
  DMR, M17, then the data modes RTTY, POCSAG, CW, SSTV Source, OOK Remotes,
  then Scope & Fox, Accessibility, Default Settings.
- **Settings > Radio** lists sections; Enter opens one, Esc goes back to the
  list on the section left. The title is the section's name.
  - TX & shift: Offset, Direction, Step, Shift Region, Auto Shift, TX Power
    Level, Custom APC, Pulse PA Hold, Pulse PA Lead, TX Status, TX Timer.
  - Scan: the scan settings.
  - Dual watch: the dual watch settings.
  - Logging: Event Log, Log During RX, Log Period, Log Level, Log Buffer.
  - USB & screen: USB Files, USB Files End, Screenshot.
  - Modem & debug: the deviations, YSF Preamble, the modem debug settings.
  A section whose settings a build does not have is not listed.

## Interfaces

`enum settingsRadioItems` and the edit code keep their item ids: a table of
sections (`ui.c`) maps the row shown to the item, `_ui_radioItem()`. The
settings themselves, their storage and the voice prompt strings do not
change.
