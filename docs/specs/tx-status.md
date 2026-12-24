<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# TX Status Line

Milestone M12.

## Behaviour
While transmitting, the main screens show on the line under the frequency
the power set, the battery voltage under load (read at each redraw, not the
10 s average of the status bar), and the time since the TX began; with a TX
timer set, the time against it (`0:42/1:00`) and a bar above the meter
that fills toward it and turns red past it. In FM the bottom meter shows the
microphone level, as it does in the digital modes.

Settings > Radio > TX status (on by default) and TX timer (Off, 30 s, 1, 2,
3, 5 min; default Off). The timer only warns: it does not end the TX (see
Open).

## Interfaces
- `rtx_txTimeMs()`: ms since the radio entered TX, 0 when not in TX
  (`rtx/rtx.h`; the rtx thread records the tick when `opStatus` becomes TX).
- `rtx_txPower()`: the power of the configuration in use, mW.
- `platform_getVbat()`, `platform_getMicLevel()`.
- `txstatus_timerS(index)`: the timer choices (`ui/ui_default.h`).
- Host link 0x67 op TX_STATUS gives the same values.

## Hardware facts
Temperature: no sensor known on this radio (**open**; one of the reference
projects shows one, see docs/references.md, Phantom-OpenGD77 README).

## Tests
Radio: values against a meter (power, voltage), time against a watch.

## Isolation
`CONFIG_TX_STATUS`; `ui/default/ui_main.c`, the settings in `ui.c` and
`ui_menu.c`.

## Open
- A real time-out (end the TX at the limit) needs each OpMode to stop an
  ongoing TX on `txDisable`; FM today only refuses to start one.
