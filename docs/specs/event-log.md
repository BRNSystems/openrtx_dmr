<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Event Log and Last Heard

## Behaviour
A ring in SPI flash records events with time: TX (mode, frequency, length),
receptions (FM over with length and level; DMR, M17, YSF caller and
destination), messages, APRS stations. A Last Heard screen lists the latest
callers per mode; the host link reads the whole log.

## Interfaces
`core/eventlog.c`: append(record), iterate newest first; fixed 32-byte
records; sector-aligned ring with a sequence number for power-fail safety
(same scheme as the inbox, `protocols/data/sms_history.c`).

## Hardware facts
Region: **open** (see `hardware-facts.md` 6): needs a reserved SPI flash
area once the TYT layout is known.

## Edge cases
Flash wear: at most one record per over; erase never during RX (stall).

## Tests
Host: ring wrap, power cut between erase and write. Radio: 100 overs,
read back.

## Isolation
`CONFIG_EVENT_LOG`; `core/eventlog.c`, `ui_lastheard.c`.
