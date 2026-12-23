<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Files in the SPI Flash, Voice Recorder

Idea from the user, 2026-12-23.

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

## Choice of file system (open question)
| Option | Licence | Fit |
|---|---|---|
| littlefs | BSD-3-Clause, library | Made for NOR flash: wear levelling, power-fail safe, ≈ 12-15 KB flash, small RAM (unverified for our config). Reuse of a library: **needs your approval** |
| FatFs in Miosix (`lib/miosix-kernel/miosix/filesystem/fat32`) | ChaN's BSD-style, already in our base | Disabled today (`WITH_FILESYSTEM`); no wear levelling, not power-fail safe on NOR: poor fit |
| Our own log-structured store | ours | Flat names, append-only files, sector-sized log with sequence numbers (the inbox scheme): small, but more work and risk |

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
