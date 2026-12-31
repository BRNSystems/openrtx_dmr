<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Limit of automatic transmissions

Each function that transmits by itself has its own switch, but nothing held all
of them together: several at once, or a station that asks again and again, can
keep the radio sending. Two settings are the ceiling over all of them.

## Settings (Settings > Security)
| Key | Menu | Values | Default |
|---|---|---|---|
| `auto_tx_minute` | Auto TX, minute | No limit, 2, 5, 10, 20, 30 | 10 |
| `auto_tx_hour` | Auto TX, hour | No limit, 10, 30, 60, 120, 300 | 120 |

Both hold for any 60 s and any 60 minutes, not for those of the clock. Counted
is in slots of 5 s and 5 min, so one comes free up to that much later.

## What counts
| Counted | With the limit reached |
|---|---|
| APRS beacons, also from other modes | held as with TX not allowed, sent when there is room |
| APRS acknowledgement | waits 30 s for room, then dropped |
| Digipeater | the packet is not repeated |
| DMR: acknowledgement of a text or a data packet, answer to a call alert or radio check | not sent, the sender repeats |
| M17: answer to a data packet, mesh relay and mesh acknowledgement | not sent, mesh tries a few times |
| Answer to a ping, DMR and M17 | not sent |
| Parrot, its callsign, text gateway | dropped, as with the share of time used up |

| Not counted | Why |
|---|---|
| PTT, messages and their repeats, games, calls, the SOS beacon and the DMR emergency | the user began them |
| PC, KISS, scripts | the user's too; scripts have `script_tx_share` |
| Acknowledgements while a file is transferred, the USB network is on or the services by radio are up | one for each packet, the exchange would stop; the services have `net_air_share` |
| SSTV, POCSAG, RTTY, CW, OOK | send only when told to |

The limit only refuses. Every other inhibit is asked as before.

## Interfaces
`core/auto_tx.h`: `autoTx_left()`, `autoTx_count()`, `autoTx_take()` and
`autoTx_takeAnswer()`. A new function that transmits by itself takes one of
them. 40 bytes of static RAM. `CONFIG_AUTO_TX`: MD-UV3x0 and the emulator,
elsewhere the functions allow everything.

## Tests
`tests/unit/auto_tx.cpp`: bursts, any minute of steady asking, both limits, the
turn of the tick counter. `aprs_opmode.cpp`: a beacon waits for room, a text of
the user does not. `dmr_opmode.cpp`: a text is not acknowledged past it.
The places in M17 and the relay have no test of their own.
