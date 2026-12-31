<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Event Log and Last Heard

Milestone M12. Builds on the M11 text log ([log.md](log.md)) and the flash
file system ([flash-files.md](flash-files.md)).

## Behaviour
Every over is recorded with its time: a transmission (mode, frequency,
length, power), a reception (mode, frequency, length, strongest and
average level; caller and destination in DMR, M17 and YSF) and a received message
(transport, sender, addressee). A Last Heard screen (Menu > Last heard)
lists the latest distinct callers, newest first, with mode and time. The
host link reads the whole log, the Last Heard list, and can send each new
record as an event. Settings > Radio > Logging > Event Log switches recording off.

## Records
32 bytes, little endian, written as they are:

| Offset | Size | Field |
|---|---|---|
| 0 | u32 | UTC time: year - 2000 (bits 26-31), month (22-25), day (17-21), hour (12-16), minute (6-11), second (0-5); 0 when unknown |
| 4 | u32 | frequency, Hz (TX frequency of a transmission, RX otherwise), as tuned; bit 31 set with a [converter](converter.md) |
| 8 | u16 | length, 0.1 s (saturates at 6553.5 s) |
| 10 | u8 | kind: 1 TX, 2 RX, 3 message, 4 crash |
| 11 | u8 | operating mode (`enum opmode`) |
| 12 | i8 | RX: strongest RSSI of the over, dBm; otherwise 0 |
| 13 | u8 | TX: power, 50 mW units; RX in DMR: colour code (bits 0-3), average level (bits 4-6: 0 none, else 1 + steps of 2 dB below the strongest, 6 for 12 dB and more), bit 7 private call; RX in other modes: average RSSI of the over, dBm (i8), 0 when unknown; message: transport (`enum sms_transport`) |
| 14 | 9 B | source: callsign or decimal ID, NUL padded, not terminated when 9 long |
| 23 | 9 B | destination, the same way |

An over is recorded when it ends: TX when the radio leaves TX; RX when the
OpMode stops hearing its mode (`rtx_rxActivity()`: FM squelch, DMR call,
M17 or YSF sync) for longer than 1 s, so a short fade does not split an
over. Overs shorter than 0.5 s are not recorded. A message when the rtx
layer counts a new one (`smsRxGeneration`).

A **crash** is recorded at the start after it (`core/crash_event.h`), if the
[crash report](diagnostics.md) has an error or the watchdog reset the radio:
the source is the cause (STACK, NO MEMORY, HARDFAULT, MEMFAULT, BUSFAULT,
USEFAULT, DEADLOCK, WATCHDOG, ERROR), the destination the address of the
instruction if it is known, the time that of the start; frequency and mode are
0. A normal power-on or a restart on request is not recorded. The full text
stays in the crash report until the next restart. MD-UV3x0 only.

## Interfaces
`core/eventlog.h` (`CONFIG_EVENT_LOG`, needs `CONFIG_FLASH_FS`):

- `eventlog_init()`: an 8-record queue on the heap (256 B); -ENOMEM.
  `eventlog_terminate()` frees it.
- `eventlog_append(record)`: from any thread, the rtx thread included. Copies
  the record into the queue under a mutex and wakes the log thread
  (`log_wake()`); never waits for flash. A full queue drops the record and
  counts it. Nothing before init or while switched off
  (`eventlog_setEnabled()`).
- `eventlog_flush()`: called by the log thread right after `log_flush()`,
  so under the same rules (never in TX, squelch rule of `log_flush_rx`), and
  at shutdown before the volume is unmounted. Appends the queue to
  `/log/events.bin`; the records leave the queue once the file is closed.
  When the file would reach `CONFIG_EVENT_LOG_FILE_MAX` (16384 B, 512
  records) it becomes `/log/events.old` first (the older one removed).
- `eventlog_read(index, records, n)`: newest first: the queue, then
  `events.bin` from its end, then `events.old`. Serialized with the flush,
  so a reader never sees a record twice or misses one during a flush.
- `eventlog_count()`, `eventlog_appended()` (records since boot, for the host
  link event), `eventlog_latest()`, `eventlog_dropped()`, `eventlog_clear()`.
- `eventlog_lastHeard(out, max)`: the newest RX records with a source, one
  per source and mode, from the newest `EVENTLOG_HEARD_DEPTH` (64) records.
  The UI and the host link both use it, so the list survives a restart.

The over tracker is in the rtx layer (`rtx/overlog.h`), called at the end of
each `rtx_task()`: it watches `opStatus`, `rxActivity`, the RSSI and the
caller fields, and appends a record when an over ends. It costs the rtx
thread one 32-byte record on its stack.

## Hardware facts
Storage: the file system (M11) on the W25Q128. No erase or write from the
rtx thread: only the log thread writes.

## Edge cases
- Flash wear: one record per over, written in batches by the log thread.
- Power cut: littlefs commits a file at close, so a cut during a flush
  loses at most the records of that flush, which stay in RAM until then. A
  file whose length is not a multiple of 32 (should not happen) is read
  without its incomplete last record.
- No volume mounted: records wait in the queue; once it is full they are
  dropped and counted.
- A long busy channel with `log_flush_rx` Off: the queue waits for the
  squelch to close; the over itself is recorded only then.

## Tests
`tests/unit/eventlog.cpp` on the Linux NVM backend: append and read back
newest first, queue full drops and counts, no volume keeps the queue,
rotation at the size limit (the ring wraps over two files), a truncated
file, clear, last heard distinct per source and mode, the time packing.
`tests/unit/overlog.cpp`: TX over, RX over with fades shorter than the hold,
short overs ignored, DMR and M17 callers, messages. Radio: 100 overs, read
back with `rtxctl.py events`.

## Isolation
`CONFIG_EVENT_LOG`; `core/eventlog.c`, `rtx/overlog.c`, the Last Heard
screen in `ui/default/ui_lastheard.c`, host link `core/hostlink_log.c`.

## Open
- APRS stations heard (positions) are not recorded yet: the APRS decoder
  has no station list; when it has one, it appends kind 4.
- Message text is not in the record (32 bytes); the inbox keeps it.
