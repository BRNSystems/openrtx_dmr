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
records in a file of the flash file system ([flash-files.md](flash-files.md)),
rotated when it reaches its size limit.

## Hardware facts
Storage: the file system region (M11).

## Edge cases
Flash wear: at most one record per over; erase never during RX (stall).

## Tests
Host: ring wrap, power cut between erase and write. Radio: 100 overs,
read back.

## Isolation
`CONFIG_EVENT_LOG`; `core/eventlog.c`, `ui_lastheard.c`.
