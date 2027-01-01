<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Files after a Power Cut

The battery may be pulled at any moment. Whatever was being written then,
the volume mounts at the next start and each file is the old one or the new
one, never empty and never a mix.

## Behaviour

- littlefs commits a file when it is closed, and a rename in one step, so a
  file is safe when it is written whole under another name, closed and
  renamed, or appended to and closed.
- `settings.ini`, profiles, CSV files, a codeplug import: temporary file and
  rename. One record of the codeplug: written in place, committed by the
  close. Logs: appended, committed by the close.
- A recording is committed every `rec_commit` seconds. A cut keeps what was
  there at the last commit, with the right length in the WAV header. One cut
  before its first commit has 0 bytes: the recorder removes such files from
  `/rec` when it starts.
- An import of several tables is safe table by table, not as a whole:
  contacts may be the new ones and channels still the old ones. Import again.

## Found by the tests and fixed

1. **A folder could vanish until the next write.** littlefs moves a file to
   another directory in two commits. After a cut between them it hides the
   entry that follows the old name in its directory, whatever that is, until
   something is written. A cut at the end of a copy from the PC
   (`/.mtp-upload`) could hide `/config`: the radio would start with the
   default settings and then save them. `fs_mount()` now finishes the move
   (`lfs_fs_mkconsistent()`), before anything is read.
2. A table with lines that were not understood (contacts, waypoints, digit
   shortcuts, zone places, OOK presets) was renamed to `.bak` before the new
   one took its name: a cut between left no table. The `.bak` is a copy now.
3. The event log and the text log removed their older file before the
   current one took its name: a cut lost it. The rename replaces it now.
4. An error other than of the flash (memory, a read) in the middle of a
   codeplug write stored the half that was done. It is dropped now.
5. Recordings of 0 bytes, above.

## Tests

`tests/unit/power_cut.cpp` runs on the NOR flash emulated in a file
(`posix_file.c`). The power goes at the first write or erase, then at the
second, until the whole job fits, and all of it in four ways
(`enum posixFlashCut`): the operation left half done, not begun, done but not
reported, or with random bits missing and a sector half erased. After each cut
the volume is mounted and compared, and the next round writes to it as the cut
left it. The real recorder thread makes the recordings, across a commit.

## Open

- A W25Q cut in the middle of an erase may read differently from one moment
  to the next. littlefs erases such a sector again before it uses it; the
  emulation does not show unstable bits.
- Not tried on the radio. To try: pull the battery while a recording runs
  and while USB Files copies.
