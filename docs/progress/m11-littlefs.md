<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M11 stage 1: littlefs, log, host link files

Branch `m11-littlefs`, from `mduv3x0p-features` at `89802ffc`. Specs:
[flash-files.md](../specs/flash-files.md) ("Stage 1"), [log.md](../specs/log.md).
Not part of this stage: the TYT codeplug migration, mass storage, the voice
recorder, text files on the screen.

## State (2026-12-23)

Done and tested on the Linux build and the emulator. **Not enabled on any
ARM target**: `CONFIG_FLASH_FS` is defined only in
`platform/targets/linux/hwconfig.h`, and `fs.c`, `log.c`, `hostlink_fs.c`
are only in `linux_src`. `openrtx_mduv3x0p_mod` is the same size as before
(text 434780, data 1968, bss 73536) and holds no `lfs_`/`fs_`/`log_`
symbols. Nothing here writes the radio's flash, and nothing formats at boot.

| Commit | Layer |
|---|---|
| `docs: specs: the file system stage 1 interface and the log` | specs first |
| `build: add littlefs as a subproject` | `subprojects/littlefs.wrap` (v2.11.3), `docs/references.md` |
| `linux: add an emulated external flash NVM area` | NVM area 1, `flash.bin`, NOR rules |
| `core: add a flash file system on the NVM API` | `core/fs.h`, `core/fs.c`, `tests/unit/fs.cpp` |
| `core: add a log written to files` | `core/log.h`, `core/log.c`, `tests/unit/log.cpp` |
| `core: mount the file system at boot and flush the log` | `openrtx.c`, `threads.c` |
| `core: add file commands to the host link` | `hostlink.h` 0x50-0x58, `hostlink_fs.c`, `tests/unit/hostlink_fs.cpp` |
| `scripts: rtxctl: add the file system commands` | `ls get put rm mkdir df log fs-format` |
| `docs: ...` | this file, the host link reference, spec corrections |

## Resume here

Stage 2, from the user's answers of 2026-12-24 (see "Stage 2" below).

- Done (committed, each built: Linux + `meson test`, ARM `mduv3x0p_mod`):
  FS host link commands moved to 0x50-0x58 (history rewritten, no commit
  uses 0x40), MDUV380_HOSTLINK.md 3.3a copied; log flush thread
  (`6d08d3a0`), setting `log_flush_rx` (`262f5c0f`) and its radio menu
  entry (`904f8dc9`); 16 MiB emulator flash (`f7be12a6`); codeplug files
  backend `cps_io_fs.c` (`ca149862`); host link CPS_READ 0x59
  (`9ef8b3f2`); MD-UV3x0 driver uses the files once migrated (`3af55b4f`);
  inbox off the flash under a volume (`bc70aa61`); UI 3.5 KB and host link
  4 KB stacks under CONFIG_FLASH_FS (`fc118bac`); CONFIG_FLASH_FS on the
  MD-UV3x0 (`a0cf3154`); host link FS_UNMOUNT 0x5A, NVM erase/write
  refused on the volume's area while mounted (`core: host link: unmount`).
- In progress: `scripts: rtxctl` migration.
- Next steps, in order: `scripts: rtxctl`: backup manifest `verified`,
  `export-codeplug`, `migrate --backup DIR --yes` (checks in "Stage 2"),
  `fs-format` asks for `--backup` when no volume is mounted (not on the
  emulator), `restore` unmounts first; tests in `test_rtxctl.py`. Then the
  docs commit (specs, MDUV380_HOSTLINK.md 1 MiB -> 16 MiB, this file), an
  emulator end-to-end run of the log thread and of `export-codeplug`, and
  the per-commit bisect check of `89802ffc..m11-littlefs` again.
- Mass storage: not started; stays the recorded next stage.

## Stage 2

Decisions taken here (user answers 2026-12-24, and where they left it to
the session):

- Flash budget accepted; littlefs unchanged.
- Log flush in its own thread (`LOG_THREAD_STKSIZE` 3072): it sleeps on a
  condition until a line is written, waits 5 s, waits again while
  transmitting or (unless the setting allows it) while the squelch is open,
  then flushes. `log_stop()` does the last flush at shutdown. Stack: 1840 B
  deepest on Cortex-M4 (`log_flush` -> `lfs_rename` -> directory compact ->
  SPI), measured with `-fstack-usage` and the objdump call graph, littlefs
  and NVM function pointers added by hand, assert and kernel error paths
  left out; about 2 KB with the thread entry and an exception frame.
- `LFS_NAME_MAX` stays 63: the longest planned name,
  `2026-12-23_1530_dmr.amb`, is 23 bytes, and the value cannot change after
  the first format.
- Codeplug files: `/cps/codeplug.rtxc` (RTXC, as `cps_io_libc.c`) and
  `/cps/rxgroups.bin` (RTXC has no RX group lists). Unused TYT slots are
  kept as empty records so indices stay valid. Opened per call, nothing
  stays open.
- The volume covers the whole 16 MB; no raw region is kept outside it. The
  inbox at 0xF00000 stays in RAM while a volume is mounted, until the
  storage branch moves it into files.
- Stacks with the file system on the radio (measured the same way): UI
  thread 2808 B deepest (a channel write through littlefs), host link
  3048 B: raised to 3584 and 4096 under CONFIG_FLASH_FS.

## Bisectability (2026-12-24)

Each commit of `89802ffc..m11-littlefs` checked out alone in a scratch
worktree and built in the devcontainer (`ghcr.io/openrtx/openrtx-devcontainer`):
`meson compile openrtx_linux` and `meson test` in a Linux build dir,
`openrtx_mduv3x0p_mod` with `cross_cm4.txt` for each commit touching code,
`scripts/test_rtxctl.py` for the scripts commit. Build dirs were reused
from one commit to the next (meson reconfigures on each change). No fixup
was needed.

| Commit | openrtx_linux | meson test | mduv3x0p_mod | test_rtxctl |
|---|---|---|---|---|
| `89802ffc` (base) | pass | 37/37 | pass | 14 pass |
| `c6d2f142` docs: specs | pass | 37/37 | n/a | n/a |
| `66a3ad24` build: littlefs | pass | 37/37 | pass | n/a |
| `64a5b991` linux: NVM area | pass | 37/37 | pass | n/a |
| `287eebb6` core: fs | pass | 38/38 | pass | n/a |
| `5806ae2e` core: log | pass | 39/39 | pass | n/a |
| `a1bc20f4` core: mount, flush | pass | 39/39 | pass | n/a |
| `5582b9ca` core: host link files | pass | 40/40 | pass | n/a |
| `fada5933` scripts: rtxctl | pass | 40/40 | n/a | 24 pass |
| `dd7bcc0d` docs | pass | 40/40 | n/a | n/a |

## Tests

- `meson test -C build_linux`: 40 of 40 pass, among them the new `File
  System Test`, `Log Test`, `Host Link FS Test` and the extended `Host Link
  NVM Test`.
- `python3 scripts/test_rtxctl.py`: 24 pass (10 new, file commands against
  a fake radio); `scripts/test_size_report.py` passes.
- Emulator end to end, in the devcontainer: listed in MDUV380_HOSTLINK.md
  1.6 and the tutorial 2.13.

## Decisions

- **The Linux volume is a new NVM area**, not the existing 1 kB state area:
  area 1, "External flash", a 1 MiB file that behaves as NOR flash (erase
  4 KiB to 0xFF, writes AND into the old bytes). littlefs then runs under
  the same rules as on a W25Q. The host link NVM test now expects two areas.
- **littlefs build:** `LFS_NO_MALLOC` (every buffer from `fs.c`, on the heap
  at mount and per open file), `LFS_NAME_MAX=63` (stored in the superblock:
  a volume made with another value does not mount the same), `LFS_NO_DEBUG`,
  `LFS_NO_WARN`, `LFS_NO_ERROR`. Asserts stay on in the Linux build; on a
  radio, `LFS_NO_ASSERT` is to be decided.
- **Geometry:** block = erase unit (4 KiB), read/program 16 B, cache 256 B,
  lookahead 16 B, block cycles 500.
- **One mutex in `fs.c`** around every call, rather than `LFS_THREADSAFE`:
  it also guards mount, format and the open-file count.
- **Errors:** littlefs codes mapped to errno names in `fs.c` (the radio's
  newlib numbers differ from Linux); a corrupt or blank volume mounts as
  -ENODEV. New host link status codes carry the Linux numbers; the new
  `wireStatus()` cases are under `CONFIG_FLASH_FS`, so MD-UV3x0 code is
  unchanged.
- **Host link commands 0x50-0x58** (the module's range in
  MDUV380_HOSTLINK.md 3.3a; 0x40-0x4F are events only). Commands are stateless; `FS_WRITE` appends only at the file's
  size, so a repeated chunk is caught; `rtxctl put` writes `<path>~` then
  renames, and treats an EINVAL after a lost response as done when the size
  shows it.
- **Writing a read-only file asserts in littlefs** rather than returning
  EBADF: documented in `fs.h` as a caller error; the host link never does it.
- **Log time** is `getTick()`: seconds since boot on a radio, the Unix time
  in ms on Linux (wider field).
- **Log flush** every 5 s from the UI thread, only while not transmitting
  and with the squelch closed; lines leave the ring only after the file is
  closed (committed).

## Cost

| | Linux x86-64 | Cortex-M4 `-Os` (objects only) |
|---|---|---|
| littlefs | 35.0 KB (`-Os`), 62.4 KB (debug) | 15.4 KB |
| `fs.c` | 3.7 KB, 56 B bss | 1.8 KB, 24 B data/bss |
| `log.c` | 1.7 KB, 68 B bss | 0.9 KB, 32 B data/bss |
| `hostlink_fs.c` | 1.7 KB | 0.8 KB |
| heap while mounted | 808 B | 740 B |
| heap per open file / directory | 384 / 56 B | 352 / 52 B |
| log ring (heap) | 2048 B | 2048 B |

The ARM total, about 19 KB, is over the plan's 15 KB budget, littlefs alone
being 15.4 KB.

## Open questions for the user

1. **Flash budget:** 19 KB on Cortex-M4 against the 15 KB of the plan.
   Accept it, or look for savings (`LFS_NO_ASSERT` on the radio saves some)?
2. **Log flush while the squelch is open:** a busy channel holds the flush
   and the ring then drops lines. Flush anyway once the ring is three
   quarters full?
3. **Where the flush runs on a radio:** the UI thread has 2 KB of stack
   (1312 B used at its deepest); `log_flush` plus littlefs adds several
   hundred bytes. Measure first, or give the flush its own thread?
4. **Emulator volume size:** 1 MiB here, the radio 16 MiB. Enough for the
   emulator?
5. **`LFS_NAME_MAX=63`:** fixed in the superblock from the first format on a
   radio; fine for names like `/rec/2026-12-23_1530_dmr.amb`?
6. Next stage, needing your decisions: the verified full backup, then the
   codeplug migration, and the mass storage option.

## Not done (later stages)

Power-cut injection tests (a test NVM device failing mid-write), the crash
report as the first log entry, modules writing to the log, enabling on the
MD-UV3x0.
