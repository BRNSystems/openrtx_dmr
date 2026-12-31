<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# SSTV Picture Saver

Follow-up of [sstv-rx.md](sstv-rx.md) on the flash file system of
[flash-files.md](flash-files.md). Build flag `CONFIG_SSTV_SAVE` (needs
`CONFIG_SSTV_RX` and `CONFIG_FLASH_FS`).

## Behaviour
- Every picture the SSTV receiver decodes, shown on the screen or not, is
  written to a file in `/sstv/` while it is received, when the setting
  "SSTV Save" asks for it. The picture on the screen is unaffected.
- "SSTV Save" (Messages > SSTV, `settings.sstv_save`): **Off**; **On**, keep
  every picture with at least 16 received rows (an eighth: a false VIS
  header with no picture after it is not kept); **Full**, keep only
  pictures with at least 120 of the 128 rows. Default **Off**: the file
  is written while the picture is received, and flash writes hold the SPI
  bus (the reason the log does not flush with the squelch open by default,
  log.md); On once radio check 2 shows the decoding is unaffected.
- "SSTV Keep" (`settings.sstv_keep`): how many pictures `/sstv/` holds, 5,
  10, 20, 50 or 100. After a picture is kept, the oldest are removed until
  the count fits. Default 20 (about 0.8 MB).
- "SSTV Pictures" (Messages > SSTV): the saved pictures, newest first; Enter
  shows one full screen, Up/Down the next older or newer, any other key
  back to the list. "No pictures" when the directory is empty or missing.
- Rows missing in the middle (signal fade) are black; when the picture ends
  early the remaining rows are black, so every file has the same size.

## File format
A Windows bitmap (BMP) of 160 × 128 pixels, 16 bits per pixel, RGB565, the
form the receiver already produces, so rows are written without
conversion. Any picture viewer opens it, and the PC needs no tool. Layout,
little-endian, from Microsoft's documentation of `BITMAPFILEHEADER`
(<https://learn.microsoft.com/en-us/windows/win32/api/wingdi/ns-wingdi-bitmapfileheader>),
`BITMAPINFOHEADER`
(<https://learn.microsoft.com/en-us/windows/win32/api/wingdi/ns-wingdi-bitmapinfoheader>)
and the `BI_BITFIELDS` colour masks:

| Offset | Bytes | Value |
|---|---|---|
| 0 | 2 | `BM` |
| 2 | 4 | file size, 41 026 |
| 6 | 4 | 0 (reserved) |
| 10 | 4 | offset of the pixels, 66 |
| 14 | 4 | info header size, 40 |
| 18 | 4 | width, 160 |
| 22 | 4 | height, **−128**: rows top-down |
| 26 | 2 | planes, 1 |
| 28 | 2 | bits per pixel, 16 |
| 30 | 4 | compression, 3 (`BI_BITFIELDS`) |
| 34 | 4 | image size, 40 960 |
| 38 | 8 | resolution, 2835 px/m (72 dpi) both ways |
| 46 | 8 | 0 colours used, 0 important |
| 54 | 12 | masks: red 0xF800, green 0x07E0, blue 0x001F |
| 66 | 40 960 | 128 rows of 160 pixels (320 B, a multiple of 4: no padding) |

Top-down rows are needed because littlefs files are written cheaply only
at their end: rewriting the middle of a file copies it from that point on.
Rows arrive in increasing order, so each is appended. A negative height is
allowed for uncompressed and bit-field bitmaps (same Microsoft page).

Why not the others: 24-bit BMP is 61 494 B (+50 %) and needs a conversion;
PNG and QOI need an encoder (and PNG deflate) on the radio for little
gain on noisy pictures. The reader on the radio accepts only this exact
header, so it can index a row by its offset.

## Names
`/sstv/NNNNN_YYYYMMDD-HHMM_mode.bmp`, for example
`/sstv/00017_20261224-1530_m1.bmp` (at most 31 bytes: SC2-180 is the
longest mode name): `NNNNN` a counter, one more than the
highest in the directory (from 00001), then the local time of the start of
the picture (RTC, the timezone setting), then the mode name in lower case.
Without `CONFIG_RTC`: `/sstv/00017_m1.bmp`. The counter, not the date, orders
the pictures, so a clock that was never set or was changed does not change
which picture is the oldest. Names that do not start with five digits and
`_`, or do not end in `.bmp`, are not pictures: the saver never removes
them and the list does not show them. The counter stops at 99999: the
saver then saves nothing until the directory is emptied (open point).

## Interfaces
- `core/sstv_file.h` (pure file work, host-testable): the header, write a
  row or a black row, check a file, read a row, make and parse names, scan
  the directory (count, lowest and highest counter), remove the oldest
  down to a count, list the newest names.
- `core/sstv_save.h`: `sstvSave_init()` attaches the saver to the receiver
  (`sstvRx_setSink`, sstv-rx.md "Picture sink") at boot. `sstvSave_busy()`
  tells whether a picture is being written (host link, tests).
- Threads: the sink calls run on the SSTV decoder thread and never touch
  the file system (its mutex may be held for a flash erase). `start()`
  copies nothing but the mode, the VIS code and a picture number, and
  starts the **saver thread** if none runs (3 KB stack, as the USB disk
  thread whose write path is the same littlefs code, `memprof` name
  "sstv sv"); `row()` copies the row into a ring of 8 rows (322 B each:
  2.6 KB, allocated with the thread); `end()` marks the picture ended.
  A full ring drops the row (it is written black) and counts it.
- The saver thread: opens the file and writes the header at the first row
  or end of a picture, appends rows (black ones for the gaps), and at the
  end pads to 128 rows, closes, removes the file if too few rows came, and
  otherwise removes the oldest pictures beyond "SSTV Keep". A new picture
  that starts while one is written closes the old one first. When nothing
  is left to do it frees the ring and ends; the next picture starts it
  again. It never takes the state mutex; it reads the settings and the
  time as plain reads, as the rtx thread does. It writes nothing while
  the radio transmits (`rtx_isTransmitting()`, checked before each write,
  waiting 100 ms at a time), as the log flush does: TX stops the receiver,
  so the rest of a picture is padded after the TX.
- Ring size: a row comes at most every 0.28 s (Robot 36: 240 lines in 36 s
  for 128 rows); 8 rows cover 2.2 s of a stalled flash (a 4 KB erase is
  45 ms typical, 400 ms at most: Winbond W25Q128FV datasheet, AC
  characteristics, tSE).
- Write errors (full volume, I/O): the file is removed and the picture
  dropped; the next picture tries again.

## Host link
- No new SSTV operation for the files: the file commands 0x50-0x5A
  (MDUV380_HOSTLINK.md 3.3) list, read and remove `/sstv/`.
- 0x64 SSTV GET_SETTINGS answers four bytes: speaker, TX source, save
  (0 Off, 1 On, 2 Full), keep index (0-4: 5, 10, 20, 50, 100).
  SET_SETTINGS takes two bytes (as before: save and keep unchanged) or
  four.
- `rtxctl.py sstv-list` lists `/sstv/`; `rtxctl.py sstv-save FILE
  --saved NAME|latest` pulls a saved picture (`.bmp` as is, any other
  name as a PNG); `sstv-save DIR --saved all` pulls every picture into a
  directory; `rtxctl.py sstv-delete NAME|all`; `sstv-settings --save
  off|on|full --keep 5|10|20|50|100`.

## Memory
Flash: one picture 41 026 B, 11 blocks of 4 KB. Heap while a picture is
written: ring 2.6 KB, thread stack 3 KB, the open file (littlefs cache,
about 0.3 KB). Nothing when no picture is written. Static: the saver's
mutex, condition and counters (tens of bytes). The UI list allocates
36 B per picture shown (at most 100: 3.6 KB) while it is open, and one row
buffer (320 B) while a picture is drawn.

## Edge cases
- Volume not mounted: the saver thread finds it at the open and drops the
  picture.
- Receive stopped mid-picture (mode change, TX): the receiver ends the
  picture, the file is completed with black rows.
- Picture removed by the PC while written: the write fails, nothing more.
- Power lost while writing: littlefs keeps the last committed state, so
  the file is shorter or missing; the reader shows missing rows black.
- A false VIS header: the file is removed at the end (too few rows).

## Tests
Host, `tests/unit/sstv_save.cpp` on the RAM-backed emulator volume of the
file system tests: header bytes, write and read back rows, black padding,
the reader refusing another header, names with and without a time,
parsing, the directory scan, pruning to a count that leaves other files
alone, the newest-first list; the saver end to end through `sstv_rx`
(start, rows with a gap, end; a short picture removed; Keep 5 with 7
pictures; a picture started while another is written). `test_rtxctl.py`:
BMP to PNG, settings with four bytes, pulling from a fake volume.

## Isolation
`CONFIG_SSTV_SAVE` in `platform/targets/MD-UV3x0/hwconfig.h`. Modules
`core/sstv_file`, `core/sstv_save`; UI entries in Messages > SSTV.

## Open
1. Counter at 99999: rename the directory's files down, or wrap.
2. Delete from the radio's list (today from the PC only).
