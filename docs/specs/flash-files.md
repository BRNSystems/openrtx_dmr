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
migration and the PC's access to the volume are later stages, after the user's decisions.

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
`ls [path]`, `get <remote> [local]`, `put <local> <remote>`, `rm [-r] <path>`,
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
   32 erase units spread over the area.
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

## The volume on the PC (USB Files, MTP)
Decided 2026-12-24: the PC sees the whole volume over USB as an MTP device
(Settings > Radio > USB Files), the way a phone shows its storage; the
radio answers each file request through `core/fs.h` and keeps running.
Spec: [mtp.md](mtp.md). The earlier design, a separate FAT disk image
inside littlefs shown as USB mass storage, was rejected and reverted.

## File browser
Asked by the user, 2026-12-24: look at the volume's files on the radio
itself, without a PC.

### Behaviour
- Main menu > Files. It opens at `/`. The top line is the directory's
  path (its end, when it does not fit), the bottom line the volume's free
  space ("1.9 MB free"). Each row is a name, directories with a `/` after
  it, and the size of a file on the right ("512 B", "12 KB", "1.5 MB").
- Without a mounted volume the screen says "No file system" and nothing
  else works; an empty directory says "Empty".
- Keys in the list: Up and Down move the selection; Enter on a directory
  enters it; Enter on a file opens the actions; Esc goes to the parent
  directory, or back to the menu at `/`. `#` opens the actions of a
  directory too.
- Actions (a small menu): View (files only), Rename, Delete. Esc goes back
  to the list.
- **Delete** asks "Delete <name>?": Enter deletes, Esc keeps it. A
  directory must be empty ("Directory not empty" otherwise); there is no
  recursive delete on the radio, the PC has `rtxctl.py rm -r`.
- **Rename** edits the name with the keypad text input of the messenger
  (multi-tap, arrows delete the last character), starting from the old
  name. Enter renames, Esc cancels. A name is refused, with a message, if
  it is empty, `.` or `..`, holds `/`, is longer than 63 bytes, or makes a
  path longer than 127 bytes. An existing file of the new name is
  **not** replaced: the browser checks with `fs_stat` first and says
  "Name exists" (`fs_rename` itself would replace it).
- **View** shows a text file page by page in the message font, word
  wrapped: Down or Right the next page, Up or Left the previous one, `1` the
  first page, `9` the last (the end of the file, for a log), Esc back to
  the list. Bytes that are not printable ASCII show as `.`; a CR or a
  tab shows as a space, so a page's characters stay the file's bytes. The top line shows the name and the position
  in percent.
- After every change (delete, rename) the directory is listed again and
  the selection kept on the same row number, or the last row.
- An error is shown on the bottom line instead of the free space until the
  next key: "Not found", "Not empty", "Name exists", "Bad name", "Name too
  long", "No space", "I/O error", or "Error -<n>".

### Editor, image viewer, new entries, screenshots (user, 2026-12-24)
- Actions also offer **Edit** (files that are not `.bmp`), **New file**
  and **New folder** (in the directory listed; an empty directory offers
  only these). A new name is typed as for Rename and refused the same
  way, or with "Name exists"; a new file opens in the editor and exists
  once it is saved.
- **Editor** (`ui_editor.c`, `core/text_edit.h`): files up to 4096 bytes
  of text (no control bytes but tab, CR, newline): "Too large" or "Not
  text" otherwise. Keys: the keypad types at the cursor with
  multi-tap (`#` a new line, again `#`; `*` punctuation), Up and Down move
  the cursor one character, Left and Right one line (where the keyboard
  has them), Enter saves, Esc deletes the character before the cursor,
  Esc held leaves (the character its press deleted comes back) and asks
  "Save changes?" for a changed text: Enter saves, `#` drops, Esc goes
  back. A save writes `<name>~` and renames it over the file. One heap
  block of about 4.5 KB while open.
- **Image viewer** (`ui_imageview.c`, `core/bmp.h`): View on a `.bmp`
  shows it scaled to fit the screen, its shape kept: uncompressed 16 bit
  (RGB565 bit fields, RGB555), 24 and 32 bit, top-down or bottom-up, up to
  1024 pixels wide. Rows are read from the file as they are drawn, one
  row held. Esc or Enter goes back.
- **Screenshots** (`core/screenshot.h`, `CONFIG_SCREENSHOT`, RGB565
  displays): MONI with the side button F1, as Settings > Radio >
  Screenshot says (Moni+F1 by default, or Off; MONI with `*` and `#` are
  the A/B side keys of dual watch) saves the screen as last drawn to
  `/screens/scrNNNN.bmp` (the highest number there plus one, up to 9999),
  in the SSTV picture format, through `shot.tmp` and a rename. A high
  beep when saved, a low one when not.

### Memory and files
- Everything the screen holds is one heap allocation made when it opens
  and freed when it closes (about 1.2 KB): one page of rows, the path, the
  rename buffer, the viewer's text chunk and its page stack. Nothing in
  `.bss`, nothing while the screen is closed.
- Only `core/fs.h`. Each operation opens and closes what it uses before it
  returns: no directory or file stays open between key presses, so a host
  link command, the log flush or `fs_unmount()` never finds the browser
  holding the volume.
- **The list is read a page at a time.** Entering a directory counts its
  entries once (one pass of `fs_dirRead`); showing a page opens the
  directory, skips to the page's first entry and reads at most a screen of
  rows. A directory of any size needs only a screen of `struct fsInfo`.
  The page is the one holding the selection: first row =
  selection - selection mod rows. Entries come in littlefs order (by name
  within a directory), not sorted again.
- The viewer reads 320 bytes at the page's offset and lays as much of it
  out as fits the screen, breaking after the last newline or space that
  fits when the next page does not start on one; the next page starts
  where this one stopped. The offsets of the last 32 pages are kept for
  Up; past them Up goes to the first page. `9` reads from 320 bytes before
  the end, after its first newline. The volume may change under the
  viewer (the log grows): a short read just ends the page.

### Where the code is
- `core/fs_path.h` (`fspath_join`, `fspath_parent`, `fspath_name`,
  `fspath_checkName`): path text, no file system calls.
- `core/file_browser.h` (`fbrowser_*`): counting and reading a page of a
  directory, a size as text, the free space, an error as text, the text
  viewer's sanitising and page break. The page fit takes a callback, so
  the tests run it without the display.
- `ui/default/ui_files.c`: the screen; the keypad text input stays in
  `ui.c`, which hands the key to it while renaming.
- `CONFIG_FILE_BROWSER` (needs `CONFIG_FLASH_FS`) in the target's
  `hwconfig.h`; Linux and MD-UV3x0.
- Stack: the browser runs fs calls on the UI thread (2 KB). Measured with
  `-fstack-usage` (see the progress file); the frames above the fs calls
  are kept small and the path buffers are in the heap block.

### Host link
No new command: the browser only reads and changes files the host link
already reaches (0x51 FS_LIST, 0x52 FS_STAT, 0x55 FS_REMOVE, 0x57
FS_RENAME). `rtxctl.py rm -r <path>` removes a directory and everything
in it from the PC: it lists the directory with FS_LIST, removes files and
then subdirectories depth first with FS_REMOVE, and the directory last.
Without `-r` a directory must be empty, as before. `rm -r /` refuses (use
`fs-format --yes`).

### Tests
- Catch2 `tests/unit/fs_path.cpp`: join (root, trailing slash, too long),
  parent (root, one level, deep), last name, name checks.
- Catch2 `tests/unit/file_browser.cpp` on the Linux volume: count and
  pages of a directory larger than a page, the last page short, a page
  past the end empty, sizes as text, error texts, text sanitising, the
  page break with a fake fit (whole text fits, break at a space, at a
  newline, a word longer than the page).
- `scripts/test_rtxctl.py`: `rm -r` depth first, refusal of `/`, `rm`
  without `-r` on a directory unchanged.
- Radio (with approval): open Files, enter `/log`, view `current.txt`,
  go to its end; rename a test file and delete it.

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
