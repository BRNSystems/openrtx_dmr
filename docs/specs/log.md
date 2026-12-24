<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Log to Files

Milestone M11, stage 1. Part of [flash-files.md](flash-files.md).

## Behaviour
Any module writes a line of text to the log with a level and its module
name. Lines collect in a RAM ring buffer and go to `/log/current.txt` on the
flash file system when the log thread flushes them. When the file reaches its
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

- `log_init(size)`: allocates the ring on the heap, `log_ringSize()` of the
  `log_ring` setting (1, 2, 4 or 8 KB; 2 KB default); -ENOMEM.
  `log_terminate()` frees it.
- `log_setLevel(level)`: lines less severe than the `log_level` setting
  (default debug: all) are dropped before they are formatted, uncounted.
- `log_fill()`: the ring's use in percent.
- `log_write(level, module, fmt, ...)`: printf-style. It formats into a
  line on the caller's stack (96 bytes), takes the log mutex only to copy
  the line into the ring, and returns. It never waits for flash. If the
  ring has no room for the whole line, the line is dropped and counted.
  Before `log_init()` it does nothing.
- `log_flush()`: serialized by its own mutex; on the radio only the log
  thread and the host link (`FS_UNMOUNT`) call it. Takes the bytes in
  the ring at the start of the flush, copies them out a 128-byte chunk at a
  time under the mutex and writes each to the file outside it. They leave
  the ring only once the file is closed, i.e. committed (littlefs commits
  at close). A count of dropped lines becomes a line of its own (`log: N
  lines dropped`) before the next text. Returns -ENODEV and keeps the lines
  when no volume is mounted; after a write error all the lines stay, so the
  next flush may repeat a few of them. Lines written during a flush wait for
  the next one. -ECANCELED after `log_stop()`.
- `log_waitLines()`: blocks until a line was written since the last call
  (a condition variable signalled by `log_write`), false once stopped.
- `log_wake()`: wakes the log thread as a line would, without a line: for
  another store flushed by the same thread, the event log
  ([event-log.md](event-log.md)).
- `log_stop()`: flushes once more, then makes `log_waitLines()` return false
  and `log_flush()` refuse, so that the volume can be unmounted.
- Rotation: before writing, if the file's size plus the bytes pending
  reaches `CONFIG_LOG_FILE_MAX` (default 32768), `previous.txt` is removed
  and `current.txt` renamed to it. `/log` is created when missing.

Calls from the rtx thread are allowed (they only copy into RAM), but the
line buffer costs 96 bytes of the caller's stack plus `vsnprintf`'s own:
on a radio, measure the rtx stack first (MDUV380_PROGRESS.md "Stack
analysis").

## Flush policy
A detached thread of its own (`threads.c`, `LOG_THREAD_STKSIZE` 3072 B,
created at init under `CONFIG_FLASH_FS`) sleeps in `log_waitLines()`. Woken
by a line, it waits the flush period (`log_period` setting: 1, 5, 15 or
60 s, default 5 s) so that the lines of that period go in one flush, and
waits again a period at a time while flushing is not allowed:

- never while transmitting (`rtx_isTransmitting()`);
- with the squelch open (`rtx_rxSquelchOpen()`), as the `log_flush_rx`
  setting says: Off (default; wait for the squelch to close), On, or once
  the ring is 50, 75 or 90 % full. Flash writes hold the SPI bus. With Off,
  a long busy channel still fills the ring and its lines are dropped (and
  counted).

After each `log_flush()` the thread also flushes the event log
(`eventlog_flush()`, under `CONFIG_EVENT_LOG`), under the same rules.

At shutdown the event log, then `log_stop()`, flush once more before the
volume is unmounted.

The stack: the deepest normal path, `log_flush` through littlefs to the
W25Q driver, needs 1840 B on Cortex-M4 (GCC 9.2 `-fstack-usage` frames
summed along the call graph from `objdump`, adding the littlefs callbacks
and NVM function pointers by hand, leaving out the assert and error-log
paths); 3072 B leaves 1.2 KB of margin.

## Hardware facts
None: the log sits on `core/fs.h`. On the W25Q a 4 KB sector erase takes
up to 0.4 s, which is why the flush never runs on the rtx thread.

## Edge cases
Ring full (drop, count, report); volume not mounted (keep; drop when full);
file write fails (lines stay, retried next flush, possibly repeated);
squelch open for a long time with `log_flush_rx` Off (no flush: the ring
fills and drops); rotation fails (keep
appending to `current.txt`); line longer than 95 characters (cut).

## Tests
`tests/unit/log.cpp` on the Linux NVM backend: line format, several lines,
ring wrap, drop count and its line, flush with no volume keeps lines,
rotation at the limit, `/log` created, a written line wakes a waiting
thread and `log_stop()` releases it, the level filter and the fill, the
values behind the settings.

## Isolation
`CONFIG_FLASH_FS` (the log has no use without it); `core/log.c`. Linux only
in stage 1.

## Open
- The crash report as the first entry after a crash (needs the radio).
- Which modules log what: a separate change per module.
- The log thread is not in a stack report yet (none on this base): add it
  when the branches are merged.
