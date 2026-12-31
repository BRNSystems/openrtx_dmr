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

Settings > Radio > TX & shift:

| Entry | Key | Values | Default |
|---|---|---|---|
| TX Status | `tx_status` | Off, On | On |
| TX Timer | `tx_timer` | Off, 0:30, 1:00, 2:00, 3:00, 5:00 | Off |
| Timer ends TX | `tx_timer_end` | Shown only, Ends TX | Shown only |
| Timer alert | `tot_alert` | Off, 10 s before, 30 s before | Off |
| PTT toggle | `ptt_toggle` | Off, On | Off |

"Ends TX" ends an FM over at the limit (`core/tx_timer.h`), the other modes only
show it. An over latched by PTT toggle always ends, after 3 minutes with the
timer off.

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
- The timer ends the TX in FM only.
