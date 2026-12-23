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
