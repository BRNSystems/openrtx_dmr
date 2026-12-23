<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Files in the SPI Flash: littlefs, Logs, Voice Recorder

Ideas and decisions from the user, 2026-12-23.

## Behaviour
- A file system in a reserved region of the 16 MB SPI flash, outside the TYT
  codeplug. Files have names and survive power cuts. Users of the flash
  (inbox, event log, GPX track, last heard, SSTV pictures, recordings, text
  notes) store files instead of each owning a fixed address.
- **Text files:** notes and message templates, readable on a screen, sent
  through the messenger, and copied to and from the PC.
- **Voice recorder:** records received voice and the microphone as encoded
  audio, plays it back through the speaker, and can transmit a recording (a
  voice beacon or a parrot).
  - M17 and FM/mic: Codec2 3200 (400 bytes/s, 1 MB ≈ 43 min); M17 frames are
    stored as received, without decoding.
  - DMR: the AMBE+2 voice frames as received (49 bits per 20 ms ≈ 310
    bytes/s), decoded at playback by `lib/openambe`.
  - A small header per file: format, mode, time, frequency, caller.
- **On the PC:** `rtxctl.py ls / get / put / rm`; a recording converts to WAV
  on the PC with codec2's `c2dec` or our AMBE decoder.

## Interfaces
- `core/fs.h`: open, read, write (append), close, remove, list, free space.
  The file system sits on the NVM API (`nvm_read`, `nvm_write`, `nvm_erase`
  on area 0 plus a region), not on the W25Qx driver, so the Linux emulator
  runs it on its file-backed NVM and the unit tests run it on a RAM device.
- `core/recorder.c`: record from the codec or rtx frames; play to
  `SINK_SPK`; TX from a file via the existing OpMode voice path.
- Host link commands: list, read, write, remove.

## Decisions (user, 2026-12-23)
- **littlefs** (BSD-3-Clause, littlefs-project/littlefs), imported as a
  meson subproject: made for NOR flash, wear levelling, power-fail safe.
- **The whole 16 MB is one littlefs volume.** Everything now at a fixed SPI
  flash address moves into files: the TYT codeplug (channels, zones,
  contacts), the inbox, later the logs, recordings and pictures. The
  calibration stays in the security registers, outside the volume.
- **Logging** is the first user: a text log in files, with the crash report
  (`rtxctl.py crash`) appended at each boot after a crash.

## Stage 1: file system, log, host link (Linux only)
Stage 1 builds the layers that do not touch the radio's flash: littlefs on
the NVM API, the log, and file access over the host link. It is enabled only
on the Linux target (emulator and unit tests). **No ARM target defines
`CONFIG_FLASH_FS`**: the MD-UV3x0 flash still holds the TYT codeplug and no
verified backup exists, so the code is not linked there. The codeplug
migration and mass storage are later stages, after the user's decisions.

### Volume
- `CONFIG_FLASH_FS` enables it; `CONFIG_FLASH_FS_AREA` is the index of the
  NVM area the volume covers (whole area, offset 0). Both in the target's
  `hwconfig.h`.
- On Linux the volume is a new NVM area 1, "External flash": a 1 MiB file
  `flash.bin` next to `state.bin`, behaving as NOR flash (4 KiB erase to
  0xFF, writes only clear bits), so that littlefs runs against the same
  rules as on a W25Q. A new file starts erased (all 0xFF).
- littlefs geometry: block = the area device's erase unit (4 KiB), block
  count = area size / block; read and program size 16 bytes, cache 256
  bytes (one W25Q page), lookahead 16 bytes (128 blocks per scan), block
  cycles 500, names up to 63 bytes (`LFS_NAME_MAX`, stored in the
  superblock), paths up to 127 bytes.
- RAM: nothing until mount. `fs_mount()` allocates the littlefs state, the
  read and program caches and the lookahead buffer in one block (740 bytes
  on Cortex-M4, 808 on x86-64); `fs_unmount()` frees it. Each open file is
  one more allocation of 352 bytes (its state, configuration and 256-byte
  cache), a directory 52, freed at close. littlefs is built with
  `LFS_NO_MALLOC`: every buffer comes from `core/fs.c`.
- Flash, measured as `-Os` Cortex-M4 objects (not linked into any radio
  image yet): littlefs 15.4 KB, `fs.c` 1.8 KB, `log.c` 0.9 KB,
  `hostlink_fs.c` 0.8 KB: 19 KB, over the 15 KB budget of the plan.
- Stack (`-fstack-usage`, Cortex-M4 frames): `hostlink_fsCommand` 296 B
  with its two path buffers, `log_flush` 184 B, `log_write` 136 B plus
  `vsnprintf`, littlefs frames up to 224 B each (`lfs_rename`), nested a few
  deep.
- **Never formatted implicitly.** At boot the firmware mounts the volume;
  if that fails (blank or corrupt) the file system stays unmounted, the log
  keeps lines in RAM, and file commands answer ENODEV. Formatting happens
  only on an explicit request: `fs_format()`, called by the host link
  FS_FORMAT command, which needs a confirm argument.

### `core/fs.h`
All functions return 0 (or a byte count) on success and a negative errno
value on failure; littlefs errors are mapped to errno names (a corrupt
volume reads as EIO, an unmounted one as ENODEV). One mutex serialises all
calls, so any thread may use them, but each call may wait for flash I/O:
never from the rtx thread.

- `fs_mount()`, `fs_unmount()`, `fs_format()` (formats and mounts; EBUSY
  while files are open), `fs_isMounted()`.
- Files: `fs_open(&file, path, flags)` with `FS_O_READ`, `FS_O_WRITE`,
  `FS_O_CREATE`, `FS_O_TRUNC`, `FS_O_APPEND`, `FS_O_EXCL`; `fs_read`,
  `fs_write` (return bytes), `fs_seek` (absolute), `fs_size`, `fs_close`. A
  file's content is committed at close (littlefs: atomic per close).
- Names: `fs_remove` (file or empty directory), `fs_rename` (replaces an
  existing file), `fs_mkdir`, `fs_stat` (type and size).
- Directories: `fs_dirOpen`, `fs_dirRead` (1 per entry, 0 at the end,
  skips `.` and `..`), `fs_dirClose`.
- `fs_usage()`: block size, block count, blocks in use.

### Log
See [log.md](log.md). The UI thread calls `log_flush()` every 5 s while the
radio neither transmits nor has the squelch open; the volume is mounted at
boot after the NVM, and the log is flushed and the volume unmounted at
shutdown.

### Host link (commands 0x50 - 0x58)
The file system commands take the range 0x50 - 0x5F, allocated to the
module in MDUV380_HOSTLINK.md 3.3a (0x40 - 0x4F are events only). Paths are absolute, without a NUL, at the
end of the payload unless said otherwise. Changes (write, remove, mkdir,
rename, format) answer EBUSY while transmitting. Every command answers
ENODEV while no volume is mounted (FORMAT excepted).

| Code | Command | Payload | Response |
|---|---|---|---|
| 0x50 | FS_INFO | - | block size u32, block count u32, blocks used u32 |
| 0x51 | FS_LIST | first entry u16, path | entries from that one, as many as fit: type u8 (1 file, 2 directory), size u32, name length u8, name; none past the end |
| 0x52 | FS_STAT | path | type u8, size u32 |
| 0x53 | FS_READ | offset u32, length u16 (1-512), path | the bytes; fewer at the end of the file |
| 0x54 | FS_WRITE | offset u32, path length u8, path, bytes (0-256) | -; offset 0 creates or truncates the file, any other offset must be the file's size (append), else EINVAL |
| 0x55 | FS_REMOVE | path | - |
| 0x56 | FS_MKDIR | path | - |
| 0x57 | FS_RENAME | old path, NUL, new path | - |
| 0x58 | FS_FORMAT | `FORMAT` (6 bytes ASCII) | -, then the volume is formatted and mounted; EINVAL without the word, EBUSY with files open |

New status codes (Linux numbers): EBADF 9, EEXIST 17, ENODEV 19, ENOTDIR 20,
EISDIR 21, EFBIG 27, ENOSPC 28, ENAMETOOLONG 36, ENOTEMPTY 39.

Commands are stateless (each opens and closes the file), so a PC that goes
away leaves no file open. A `put` from `rtxctl.py` writes `<path>~` and
renames it over `<path>` at the end, so a cut transfer never replaces a
good file.

### `rtxctl.py`
`ls [path]`, `get <remote> [local]`, `put <local> <remote>`, `rm <path>`,
`mkdir <path>`, `log [--previous]`, `df`, `fs-format --yes` (refuses
without `--yes`).

### Tests (stage 1)
- Catch2 `tests/unit/fs.cpp` on the Linux NVM backend in a fresh
  `XDG_STATE_HOME`: format and mount, a blank volume does not mount, files
  across a remount, append, seek, directory listing, rename and remove,
  errors, usage, EBUSY on format with a file open, a file larger than the
  caches. The NOR rules of the emulated flash (erase to 0xFF, writes only
  clear bits) are in `tests/unit/hostlink_nvm.cpp`.
- Catch2 `tests/unit/log.cpp`: line format, ring wrap, drops when full and
  the drop line, flush to the file, rotation at the size limit, lines kept
  while the volume is unmounted.
- Catch2 `tests/unit/hostlink_fs.cpp`: every command, bounds and refusals.
- `scripts/test_rtxctl.py`: the file commands against a fake radio.
- Emulator end to end: `fs-format --yes`, `put`, `get`, `ls`, `mkdir`, `rm`,
  `log`, and the files after a restart. The emulator's default RSSI
  (-100 dBm) holds the squelch open, which holds the log flush: set
  `rssi -140` in its shell first.
- Not yet: power cuts injected at each write (needs a test NVM device that
  fails mid-operation; next stage).

## Migration from the TYT layout
The TYT codeplug cannot stay in place once the volume covers the flash, and
RAM cannot hold it (up to 1.6 MB). The firmware already reads it
(`cps_io_native_MDUV3x0.c`), so:

1. `rtxctl.py backup --verify`: a full, verified backup on the PC is the
   precondition; `migrate` refuses without a backup of this radio made in
   the last hour (manifest radio name and time).
2. The radio exports its codeplug over the host link in the OpenRTX file
   format (the RTXC format `cps_io_libc.c` reads on Linux and
   `scripts/rtxc_editor.py` edits), and the inbox as its records.
3. The PC checks the export (it parses with `rtxc_editor.py`), then asks the
   radio to format the volume over the whole flash.
4. The PC writes the files back; the radio reboots and reads its codeplug
   from the file from then on.
5. Going back to the stock firmware: restore the backup (`rtxctl.py restore
   ... "External flash"`), which puts the TYT layout back byte for byte.

After the migration the TYT CPS no longer reads the radio's codeplug while
it runs OpenRTX; channels are edited on the radio (`CONFIG_CPS_EDIT`) or
with `rtxc_editor.py` and copied over the host link.

## Logging
- `core/log.h`: `log_write(level, module, text)`; a RAM ring buffer (a few
  KB) written by any thread without blocking it; the UI thread flushes it to
  `/log/current.txt` at most every few seconds and never while the squelch
  is open or the radio transmits (flash writes stall the SPI bus, not the
  CPU, but the rtx thread must not wait for them).
- Rotation at a size limit to `/log/previous.txt`.
- `rtxctl.py log` reads it; the crash report of the boot is its first entry.

## Mass storage (asked by the user)
littlefs is not a format a PC can mount, so a USB mass storage mode cannot
show the littlefs volume directly. Options, to decide before M11:

| Option | How | Cost |
|---|---|---|
| Host link file access only | `rtxctl.py ls/get/put/rm`, and a FUSE mount on Linux built on it | no firmware USB change |
| A FAT image file inside littlefs | the radio shows one file (e.g. 4 MB) as the disk while in mass storage mode, the PC formats it FAT; the radio reads it with FatFs | USB MSC class (the ST library here has CDC only, tinyusb has MSC); two file systems |
| An emulated FAT view of littlefs | a read-mostly FAT directory built on the fly from the littlefs files | complex; PC writes are hard to map back |

The F405 OTG_FS has enough endpoints for serial and mass storage at once
(RadioFoundry `hardware-dm1701.md` 16: 3 IN and 3 OUT).

## Hardware facts
- 4 KB sector erase, 256-byte pages (`W25Qx.c` `SECT_SIZE`, page writes in
  `core/backup.c`).
- Free region: **depends on the TYT flash layout** (`hardware-facts.md` 6):
  codeplug 0x002000-0x03FFFF and 0x110000-0x19FFFF; the user-ID database
  extent is not known.
- A sector erase takes tens of milliseconds and holds the SPI bus
  (`W25Qx.c` `nvm_api_erase`): the recorder pre-erases ahead of writing and
  never erases from the rtx thread.

## Edge cases
Flash full while recording (stop, keep what is written); power cut while
recording (file ends at the last whole page); a recording while the
messenger writes the inbox (one owner of the bus at a time, done by the
driver); playback during RX (RX audio wins or is muted, a setting).

## Tests
Host: file system on a RAM NVM device with power cuts injected at each write;
recorder header round trip. Radio: record and play an M17 and a DMR call;
copy a text file both ways.

## Isolation
`CONFIG_FLASH_FS`, `CONFIG_VOICE_RECORDER`; `core/fs.c` (or the library
under `lib/`), `core/recorder.c`, `ui_files.c`; the inbox moves onto files
in its own later commit.
