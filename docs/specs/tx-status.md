<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# TX Status Line

## Behaviour
While transmitting, the screen shows the set power, battery voltage under
load, TX time and the time-out bar, and in FM the mic level.

## Interfaces
UI only, from `state` (battery), rtxStatus (power), `platform_getMicLevel()`.

## Hardware facts
Temperature: no sensor known on this radio (**open**; the reference shows
one, PH README).

## Tests
Radio: values against a meter.

## Isolation
`CONFIG_TX_STATUS`; `ui_main.c` only.
