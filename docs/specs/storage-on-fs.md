<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# All Storage on the File System

Branch `storage-to-fs`. Follows [flash-files.md](flash-files.md): once the
littlefs volume covers the whole 16 MB SPI flash, everything the radio keeps
moves into files. The codeplug already did (`cps_io_fs.c`); this spec covers
the rest:

1. the settings and the VFO, today in sector 11 of the MCU flash;
2. the inbox (`sms_history`), today a raw ring at SPI flash 0xF00000, which
   answers EBUSY while a volume is mounted, so nothing received is kept;
3. a DMR user database (ID to callsign and name), the replacement of the
   TYT one that the format of the volume erased.

Each is its own build flag, all need `CONFIG_FLASH_FS`, all are enabled for
the MD-UV3x0 and the Linux target:

| Flag | What |
|---|---|
| `CONFIG_SETTINGS_FILE` | settings and VFO in `/sys/settings.bin` |
| `CONFIG_SMS_FILE` | the inbox in `/sms/inbox/` (needs `CONFIG_SMS_HISTORY`) |
| `CONFIG_USER_DB` | DMR ID lookup in `/db/users.bin` (needs `CONFIG_DMR` to be shown) |

Without a flag the behaviour is the one before this branch.

## Rules for every file

- **Never destroy data on the way.** Nothing here formats, erases the MCU
  settings sector, or removes a file it cannot read. A file that does not
  parse is renamed to a `.bad` name (one kept, the newest), and the radio
  goes on with the next source.
- **Atomic replacement.** A file is written whole under a temporary name,
  closed (littlefs commits a file at close), then renamed over the old one
  (littlefs renames atomically). A power cut leaves the old file or the new
  one, never a mix.
- **Checked on read.** Each file has a header with a magic number, a format
  version, the sizes of what follows, and a CRC (CRC-16/CCITT of
  `core/crc.h`) over the payload. A wrong magic, size or CRC makes the file
  unreadable, never partly used.
- **No volume, no file.** While no volume is mounted (a radio still on the
  TYT layout, a corrupt volume, the PC unmounted it with `FS_UNMOUNT`) each
  user falls back to what it did before the branch.

## Boot order

`platform_init()`, then `fs_mount()`, then `state_init()` (it reads the
settings file), then `log_init()` with the log settings just read, which
logs the mount result. Before, the log was set up first and the volume
mounted after the settings were read. At shutdown the settings are saved
(`state_terminate()`) before the log is stopped and the volume unmounted.

## 1. Settings and VFO: `/sys/settings.bin`

**Replaced:** with `CONFIG_SETTINGS_INI`, as on the MD-UV3x0 and Linux, the radio
keeps them in `/config/settings.ini` only ([config-files.md](config-files.md)). It
reads `settings.bin` only when that file is missing, and never writes it. The
sector 11 of the MCU flash belongs to the program on the MD-UV3x0. What follows
describes the older file.

### File

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `OSTF` (0x4654534F, little endian) |
| 4 | 2 | format version, 1 |
| 6 | 2 | bytes of the settings that follow (S) |
| 8 | 2 | bytes of the VFO channel that follow (C) |
| 10 | 2 | CRC-16/CCITT over the S + C payload bytes |
| 12 | 4 | reserved, 0 |
| 16 | S | `settings_t` as in RAM |
| 16 + S | C | `channel_t` of the VFO as in RAM |

The file size must be exactly 16 + S + C. S and C are stored so that a
newer firmware, whose `settings_t` grew at its end (fields are only
appended), reads an older file: the bytes present are taken and the rest
come from `default_settings` (from `cps_getDefaultChannel()` for the
channel). An older firmware reading a newer file takes its first bytes. The
range checks of `state_init()` run after the load, as for the sector.

### Load, at boot

1. `/sys/settings.bin`: used if it checks.
2. `/sys/settings.tmp`: a save cut between the close and the rename leaves a
   complete temporary file; used if it checks.
3. `nvm_readSettings()`, `nvm_readVfoChannelData()`: the state file of the
   emulator. The MD-UV3x0 has none: its settings sector belongs to the
   program since 2026-12-31.
4. The defaults.

A `settings.bin` present but failing the checks is renamed
`/sys/settings.bad` before going on, so the next save does not replace the
evidence.

### Save

`state_flushSettings()` (UI thread, 2 s after the last change, never while
transmitting or with the squelch open) and `state_terminate()` write
`/sys/settings.tmp` whole (header, settings, channel), close it, rename it
over `/sys/settings.bin`. `/sys` is created when missing. A failed save
leaves the old file; it is tried again at the next change, as before.

If the settings came from the sector or the defaults while a volume is
mounted, the first flush saves even without a change, so the file exists
after the first boot.

While no volume is mounted the save goes to `nvm_writeSettingsAndVfo()`,
which is -ENODEV on the MD-UV3x0: a radio without a volume runs with the
defaults and forgets changes when switched off, until the volume is back.

### RAM and stack

The payload (about 0.6 KB on Cortex-M4) is read into a heap buffer to check
the CRC, freed before the load returns. A save streams from `state` and
needs no buffer. The deepest path is a save whose rename compacts a
directory, from the UI thread: measured against `UI_THREAD_STKSIZE` (3584 B
under `CONFIG_FLASH_FS`), see the progress file.

## 2. Inbox: `/sms/inbox/`

The ring of `sms_history.c` is kept: 64 sectors of 4096 bytes, 36 records of
112 bytes each, the same records and CRC. Only the storage backend changes
(`struct sms_history_storage`: read, write, erase on byte offsets).

- Sector `n` is the file `/sms/inbox/NN` (`NN` two hex digits, 00 to 3F). A
  missing file, or the bytes past its end, read as erased (0xFF), so an
  empty inbox costs no space.
- Erase of a sector removes its file.
- A write updates the sector in a 4 KB RAM copy and writes the file whole,
  trailing erased bytes left out, through `NN.tmp` and a rename. A record is
  then on the flash when the append returns.
- The 4 KB copy holds the last sector read: the scans of the ring read
  sector by sector, so a scan opens each file once. The copy is dropped
  when the file system changes under it (a format, a mount, a remove or a
  rename by the host link): `fs_generation()` counts these.
- The copy is allocated when the store is set up with a volume mounted, and
  stays (4 KB heap). Without a volume at boot the raw ring at 0xF00000 is
  used as before (a radio still on the TYT layout).
- The old raw inbox is not migrated: on a formatted volume it is gone, and
  on a TYT layout radio the raw ring is still used.

## 3. DMR user database: `/db/users.bin`

The TYT database lived in the vendor area of the SPI flash and was erased
by the format of the volume; its layout is not needed. The database is
built on the PC from a CSV and copied to the radio.

### File

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `OUDB` (0x4244554F, little endian) |
| 4 | 2 | format version, 1 |
| 6 | 2 | record size R, at least 24 |
| 8 | 4 | record count N |
| 12 | 2 | CRC-16/CCITT of bytes 0 to 11 |
| 14 | 2 | reserved, 0 |
| 16 | N x R | records, ascending by ID, no ID twice |

Record (24 bytes; a larger R keeps these first): ID u24 little endian,
callsign 8 bytes, name 13 bytes, both ASCII, padded with NUL, not
terminated when full. The file size must be 16 + N x R. The records have no
CRC of their own: reading them all at boot would take seconds (300 000
users are 7 MB). `rtxctl.py` reads the file back and compares it.

### Lookup

`userdb_lookup(id, entry)` opens the file, checks the header and the size,
and binary searches the records (about 19 reads for 300 000 users). It
remembers the last ID asked and its answer, so the screen, redrawn many
times during a call, reads the flash once per caller; the memory is dropped
when `fs_generation()` changes. Returns 0, -ENOENT when the ID is not
there, -ENODEV without a volume or a database, -EIO for a file that does
not check.

The main screen in DMR shows, during a received call, the callsign and the
name of the caller instead of its ID when the ID is found, the ID
otherwise.

### Import from the PC

- `rtxctl.py userdb-build CSV OUT`: radioid.net's `user.csv` (columns
  `RADIO_ID`, `CALLSIGN`, `FIRST_NAME`, any order, header row needed; other
  columns ignored) to the binary file. IDs outside 1 to 16777215 and
  repeated IDs are dropped (the first one kept). `--prefix 231,262` keeps
  IDs whose decimal form starts with one of the prefixes, `--limit N` the
  first N after sorting.
- `rtxctl.py userdb-import CSV` builds it the same way and copies it with
  `put` to `/db/users.bin` (through `users.bin~` and a rename), creating
  `/db`, then reads it back and compares.
- The host link needs no new command: the files are reached by `ls`, `get`,
  `put`, `rm`. A big database is slow to copy (256 bytes per command):
  `--prefix` keeps it small.

## Tests

- Catch2 on the Linux NVM flash device, with **power cuts injected**: a test
  hook of the emulated NOR flash (`posix_flash`) fails every write and
  erase after a given count, the cut write keeping only its first half. A
  test repeats a save with the cut moved one operation further each time,
  remounts, and checks that the settings load as the old or the new ones,
  never as defaults or a mix; the same for an inbox append (the record is
  there or not, the others intact).
- Settings file: round trip, migration from a stand-in sector, `.tmp` used
  after a cut before the rename, a corrupt file renamed `.bad` and the
  sector used, an older (shorter) file filled with defaults, no volume.
- Inbox on files: append, span, read back, wrap of the ring over 64
  sectors, the cache dropped after a format.
- User database: lookup hits, misses, first and last record, bad magic,
  size and CRC, no file, the remembered answer dropped after a new file.
- `scripts/test_rtxctl.py`: CSV parsing (header, prefixes, duplicates,
  truncation of long names), the binary layout, the import over the fake
  file system radio.

## Radio checks (user's approval needed)

1. First boot of this firmware on the formatted radio: the settings match
   those before (taken from the sector), `rtxctl.py ls /sys` shows
   `settings.bin` after a few seconds.
2. Change a setting, restart: it stays. Pull the battery during a save
   (hard to time; at least a few restarts right after a change): the radio
   boots with the old or the new value.
3. Receive an SMS, restart: it is in the inbox.
4. `rtxctl.py userdb-import user.csv --prefix <own>`; a DMR call shows the
   caller's callsign and name.
5. `rtxctl.py stacks` after saves and lookups: the UI thread below its
   size.
