<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Log to Files

Milestone M11, stage 1. Part of [flash-files.md](flash-files.md).

## Behaviour
Any module writes a line of text to the log with a level and its module
name. Lines collect in a RAM ring buffer and go to `/log/current.txt` on the
flash file system when the UI thread flushes them. When the file reaches its
size limit it becomes `/log/previous.txt` (the older one is removed) and a
new `current.txt` starts. `rtxctl.py log` prints the file from the PC.

Line format, one line per call, at most 95 characters plus the newline
(longer text is cut):

```text
    12.345 I fs: mounted, 3 of 256 blocks used
```

seconds since boot with milliseconds, right aligned in 10 columns (on
Linux the tick is the Unix time, so the field is wider), the
level letter (E error, W warning, I info, D debug), the module name, a
colon, the text.

## Interfaces
`core/log.h`:

- `log_init()`: allocates the ring (`CONFIG_LOG_BUFFER_SIZE`, default
  2048 bytes) on the heap; -ENOMEM. `log_terminate()` frees it.
- `log_write(level, module, fmt, ...)`: printf-style. It formats into a
  line on the caller's stack (96 bytes), takes the log mutex only to copy
  the line into the ring, and returns. It never waits for flash. If the
  ring has no room for the whole line, the line is dropped and counted.
  Before `log_init()` it does nothing.
- `log_flush()`: called from one thread (the UI thread). Takes the bytes in
  the ring at the start of the flush, copies them out a 128-byte chunk at a
  time under the mutex and writes each to the file outside it. They leave
  the ring only once the file is closed, i.e. committed (littlefs commits
  at close). A count of dropped lines becomes a line of its own (`log: N
  lines dropped`) before the next text. Returns -ENODEV and keeps the lines
  when no volume is mounted; after a write error all the lines stay, so the
  next flush may repeat a few of them. Lines written during a flush wait for
  the next one.
- Rotation: before writing, if the file's size plus the bytes pending
  reaches `CONFIG_LOG_FILE_MAX` (default 32768), `previous.txt` is removed
  and `current.txt` renamed to it. `/log` is created when missing.

Calls from the rtx thread are allowed (they only copy into RAM), but the
line buffer costs 96 bytes of the caller's stack plus `vsnprintf`'s own:
on a radio, measure the rtx stack first (MDUV380_PROGRESS.md "Stack
analysis").

## Flush policy
The UI thread flushes at most every 5 s (`LOG_FLUSH_PERIOD_MS`), and only
while the radio neither transmits (`rtx_isTransmitting()`) nor has the
squelch open (`rtx_rxSquelchOpen()`): flash writes hold the SPI bus. At
shutdown the log is flushed once more before the volume is unmounted.

## Hardware facts
None: the log sits on `core/fs.h`. On the W25Q a 4 KB sector erase takes
up to 0.4 s, which is why the flush never runs on the rtx thread.

## Edge cases
Ring full (drop, count, report); volume not mounted (keep; drop when full);
file write fails (lines stay, retried next flush, possibly repeated);
squelch open for a long time (no flush: the ring fills and drops); rotation fails (keep
appending to `current.txt`); line longer than 95 characters (cut).

## Tests
`tests/unit/log.cpp` on the Linux NVM backend: line format, several lines,
ring wrap, drop count and its line, flush with no volume keeps lines,
rotation at the limit, `/log` created.

## Isolation
`CONFIG_FLASH_FS` (the log has no use without it); `core/log.c`. Linux only
in stage 1.

## Open
- A busy channel holds the squelch open and so the flush: should the UI
  thread flush anyway once the ring is, say, three quarters full, accepting
  a short SPI stall while receiving?
- The crash report as the first entry after a crash (needs the radio).
- Which modules log what: a separate change per module.
- On the radio: flush on the UI thread (2 KB stack) or a thread of its own;
  littlefs needs a few hundred bytes of stack per call.
