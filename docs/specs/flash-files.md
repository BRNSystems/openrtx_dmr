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
- On Linux the volume is a new NVM area 1, "External flash": a 16 MiB file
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
See [log.md](log.md). A thread of its own flushes the log, by default 5 s
after a line and never while transmitting or (by default) with the squelch
open; the volume is mounted at boot after the NVM, and the log is flushed
and the volume unmounted at shutdown.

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
| 0x59 | CPS_READ | kind u8 (1 contact, 2 channel, 3 zone, 4 RX group), first u16 | count u8, then per record present u8 and the record (contact 39 B, channel 94 B, zone 34 B header and 64 i32 channel indices, -1 past its count, RX group count u8 and 32 u32 IDs); answers whether or not a volume is mounted; RX groups ENOTSUP without `CONFIG_DMR` |
| 0x5A | FS_UNMOUNT | - | -; flushes the log and unmounts, so that the PC may write the flash area; ENODEV when none is mounted |

New status codes (Linux numbers): EBADF 9, EEXIST 17, ENODEV 19, ENOTDIR 20,
EISDIR 21, EFBIG 27, ENOSPC 28, ENAMETOOLONG 36, ENOTEMPTY 39.

Commands are stateless (each opens and closes the file), so a PC that goes
away leaves no file open. A `put` from `rtxctl.py` writes `<path>~` and
renames it over `<path>` at the end, so a cut transfer never replaces a
good file.

### `rtxctl.py`
`ls [path]`, `get <remote> [local]`, `put <local> <remote>`, `rm <path>`,
`mkdir <path>`, `log [--previous]`, `df`, `fs-format --yes` (refuses
without `--yes`; while the radio has no volume, that is while it may still
hold the TYT codeplug, it also needs `--backup DIR`, except on the
emulator), `export-codeplug DIR`, `migrate --backup DIR [--yes]`.
`restore` sends `FS_UNMOUNT` first. While a volume is mounted the radio
answers EBUSY to NVM writes and erases on its area.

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

The backup is made only when the user says so; nothing below runs by
itself.

1. `rtxctl.py backup DIR --verify`. `migrate --backup DIR` refuses unless
   the manifest says it was made with `--verify`, by this radio (name), in
   the last hour, the files match their sha256, and the radio still holds
   them: areas up to 4 KB compared whole, larger ones (the 16 MB flash) at
   32 erase units spread over the area, or whole with `--full-compare`
   (also on `fs-format`; 38 s on the emulator against 2 s).
2. The PC reads the codeplug with `CPS_READ` (0x59) and builds
   `codeplug.rtxc` (the RTXC format of `cps_io_libc.c` and
   `scripts/rtxc_editor.py`; unused TYT slots stay as empty records, so
   channel and contact indices do not move; zone members past the channel
   count are dropped) and `rxgroups.bin` (one 32 x u32 record per RX group,
   0-terminated, list 1 first). It parses the export back and saves both
   files in the backup directory. Without `--yes` it stops here, the radio
   unchanged.
3. With `--yes`: refuses if `/cps/codeplug.rtxc` exists, formats the
   volume over the whole flash, writes `/cps/rxgroups.bin`, then
   `/cps/codeplug.rtxc` (the file whose presence switches the radio over),
   and reads both back.
4. The user restarts the radio: `cps_open` sees the file and every
   codeplug read and channel write goes to it (`cps_io_fs.c`). A volume
   without the file reads nothing from the raw flash, and channel writes
   answer EBUSY.
5. Going back to the stock firmware: `rtxctl.py restore DIR "External
   flash" --yes` unmounts the volume and puts the TYT layout back byte for
   byte.

Lost on the way: the TYT user database (DMR ID to name) and whatever else
TYT keeps outside the codeplug; the inbox at 0xF00000 stays in RAM while a
volume is mounted (`sms_history` keeps off the flash).

After the migration the TYT CPS no longer reads the radio's codeplug while
it runs OpenRTX; channels are edited on the radio (`CONFIG_CPS_EDIT`) or
with `rtxc_editor.py` and copied over the host link.

## Logging
- `core/log.h`: `log_write(level, module, text)`; a RAM ring buffer (a few
  KB) written by any thread without blocking it; a log thread flushes it to
  `/log/current.txt` at most every few seconds and never while the squelch
  is open or the radio transmits (flash writes stall the SPI bus, not the
  CPU, but the rtx thread must not wait for them).
- Rotation at a size limit to `/log/previous.txt`.
- `rtxctl.py log` reads it; the crash report of the boot is its first entry.

## Mass storage (asked by the user)
littlefs is not a format a PC can mount, so a USB mass storage mode cannot
show the littlefs volume directly. Options:

| Option | How | Cost |
|---|---|---|
| Host link file access only | `rtxctl.py ls/get/put/rm`, and a FUSE mount on Linux built on it | no firmware USB change |
| A disk image stored in littlefs | the radio shows a disk kept as files inside littlefs; the PC formats it FAT and uses it as a USB stick | USB MSC class (the ST library here has CDC only); a block layer over files |
| An emulated FAT view of littlefs | a read-mostly FAT directory built on the fly from the littlefs files | complex; PC writes are hard to map back |

Stage 3 builds the second, `CONFIG_USB_MSC`, off by default: a USB disk
for the PC's own files. The radio does not read FAT (no new library); its
own files stay reachable over the host link. The F405 OTG_FS has enough
endpoints for serial and mass storage at once (RadioFoundry
`hardware-dm1701.md` 16: 3 IN and 3 OUT), but the radio switches between
them instead (below), which needs no composite descriptor.

### The disk
- 512-byte sectors, kept in 4 KB chunks, one littlefs file per chunk:
  `/usb/disk/` holds `info` (the sector count, u32) and chunk `i` as
  `/usb/disk/HH/CC`, `HH` = i / 64 and `CC` = i % 64 in hex: 64 files a
  directory, since littlefs looks a name up through the whole directory. A missing chunk reads as zeros, so a new disk
  costs nothing until the PC writes; a chunk the PC fills with zeros is
  removed. One file per chunk, because littlefs rewrites a file from the
  written offset to its end: a single image file would rewrite megabytes
  for each FAT update.
- Size: the `usb_disk_size` setting (1, 2, 4, 8 MB; 2 MB default) when the
  disk is made. An existing disk keeps the size in `info`, so a changed
  setting never cuts a disk short; remove `/usb/disk` to make a new one.
- A chunk is written as littlefs writes a file: the old one stays until
  the new one is closed, so a power cut or unplug leaves each chunk old or
  new, never torn. A WRITE command's chunks are all closed before its
  status goes back to the PC, so what the PC was told is written is on the
  flash.

### Why the PC can never write the volume under the radio
- The PC is never given the volume. The disk's block layer (`core/msc.c`)
  has no NVM handle: it reads and writes through `fs_open`, `fs_read` and
  `fs_write` on the chunk files of `/usb/disk/` only, with paths it builds
  from a sector number it checked against the disk's size. No sector
  number reaches littlefs metadata, another file or the raw flash.
- So the radio keeps its volume mounted while the disk is shown, littlefs
  stays the one writer of the flash, and the radio's files and the PC's
  disk share the free space.
- The raw NVM path of the host link (`NVM_WRITE` and `NVM_ERASE`) is gone
  while the disk is shown: the USB port is the mass storage device, not
  the serial port, and the host link thread has no link. Back in serial
  mode the NVM commands refuse the volume's area while it is mounted
  (stage 2).

### Switching
- Settings > Radio > USB Disk: entering it shows "USB disk: connect the
  radio to the PC" and switches the USB port from the serial port to the
  disk: the device detaches, comes back as a mass storage device (no
  serial port, no host link), and the disk thread starts. Leaving it
  (Back, or the PC ejecting the disk) stops the thread after the command
  in progress, closes the disk, and the port comes back as the serial
  port.
- At boot the port is always the serial port: the mode is not a setting.
- `rtxctl.py` cannot reach the radio while the disk is shown.

### Protocol (USB Mass Storage Bulk-Only Transport 1.0, SCSI)
One LUN; Get Max LUN answers 0; Bulk-Only Mass Storage Reset re-arms the
command phase. Commands: TEST UNIT READY, REQUEST SENSE, INQUIRY, MODE
SENSE (6) and (10) (not write protected), START STOP UNIT (eject ends the
mode), PREVENT ALLOW MEDIUM REMOVAL, READ FORMAT CAPACITIES, READ
CAPACITY (10), READ (10), WRITE (10), VERIFY (10), SYNCHRONIZE CACHE (10).
Anything else fails with ILLEGAL REQUEST, INVALID COMMAND OPERATION CODE.
A sector past the end fails with LOGICAL BLOCK ADDRESS OUT OF RANGE; the
data of a failed WRITE is read and dropped. A failed file write answers
MEDIUM ERROR, WRITE ERROR. A CBW of the wrong size or signature stalls
both endpoints until the reset. An answer shorter than the PC asked for
ends with a short or zero-length packet and the residue in the CSW.

### Isolation and cost
`CONFIG_USB_MSC` (needs `CONFIG_FLASH_FS`): `core/msc.c` (BOT and SCSI,
hardware-agnostic, unit tested on Linux), the ST class driver
`platform/mcu/STM32F4xx/drivers/usb_msc.c`, the menu entry. RAM only while
the disk is shown: the 4 KB chunk buffer and the disk thread's stack.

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
