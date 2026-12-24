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
  uses 0x40), MDUV380_HOSTLINK.md 3.3a copied; log flush thread, setting
  and menu entry; 16 MiB emulator flash; codeplug files backend
  `cps_io_fs.c`; host link CPS_READ 0x59; the MD-UV3x0 CPS driver reads the
  files once migrated (and nothing from the raw flash on a volume without
  them); inbox off the flash under a volume; UI 3.5 KB and host link 4 KB
  stacks under CONFIG_FLASH_FS; CONFIG_FLASH_FS on the MD-UV3x0; host link
  FS_UNMOUNT 0x5A, NVM erase/write refused on the volume's area while
  mounted; `rtxctl.py` migration (`backup --verify` manifest, `migrate`,
  `export-codeplug`, `fs-format --backup`, `restore` unmounts first);
  log settings (flush during RX, period, level, ring size) and their menu
  entries; specs and MDUV380_HOSTLINK.md 2.13, 2.14, 3.3.
- Emulator end to end (2026-12-24, devcontainer): fs-format, df (4096
  blocks), the log thread flushes only after `rssi -140`, `export-codeplug`
  of the default codeplug equals it (channels, contacts, zone), `migrate`
  refuses without a backup, without `--yes`, and after the flash changed
  since the backup; with a fresh backup and `--yes` it writes `/cps`; a
  second run refuses; `restore` unmounts and puts the flash back (5 units
  written).
- Bisect check of all 30 commits of `89802ffc..m11-littlefs` after the
  stage 2 rewrite (2026-12-24): each builds alone (`openrtx_linux`,
  `openrtx_mduv3x0p_mod`), `meson test` passes at each (37 rising to 42),
  `test_rtxctl.py` passes at each scripts commit (14, 24, 31 tests).
- Stage 2 answers applied: 3.3a row copied, `--full-compare`.
- Stage 3, mass storage (`CONFIG_USB_MSC`, defined commented out in
  `platform/targets/MD-UV3x0/hwconfig.h`, so in no build):
  spec (flash-files.md "Mass storage"); `core/msc.c` BOT and SCSI over
  4 KB chunk files in `/usb/disk/HH/CC`, `USB Disk Test` (5 cases);
  setting `usb_disk_size` (1-8 MB, 2 MB); `interfaces/usb_disk.h` and the
  STM32 class driver `usb_msc.cpp`; Settings > Radio "USB Disk" (a screen
  "Connect to the PC", or "No disk" when `usbDisk_start()` failed; Back or
  the PC's eject calls `usbDisk_stop()`, and so does any other screen
  taking over, such as low battery) and "USB Disk Size"; four strings
  appended to the English and Spanish tables (`usbDisk`, `usbDiskSize`,
  `usbDiskConnect`, `usbDiskFailed`); `DISK_THREAD_STKSIZE` 3072 from the
  measurement below; MDUV380_HOSTLINK.md 2.15 (Scripting is now 2.16).
  Builds at every commit; 43 tests. With `CONFIG_USB_MSC` defined, a
  scratch `build_msc` (cross_cm4.txt) builds and links
  `openrtx_mduv3x0p_mod`, `openrtx_mduv3x0p`, `openrtx_mduv3x0` without
  warnings in the new code: `mduv3x0p_mod` flash 465872 B against 462192 B
  without (+3.6 KB).
- In progress: nothing uncommitted.
- Next step for mass storage: the radio checks below (flashing needs the
  user's approval), then `CONFIG_USB_MSC` on. At the merge onto
  `mduv3x0p`: `memprof_registerThread("disk")` as the first line of
  `diskThreadFunc()` in `usb_msc.cpp` (the stack registry is not on this
  branch; a thread started again under the same name replaces its entry),
  and regenerate `voiceprompts.vpc` (four more strings). Later: a recursive
  `rtxctl.py rm` to drop a disk (today one file at a time).

### Disk thread stack (2026-12-24)

Measured as in MDUV380_PROGRESS.md "Stack analysis": a copy of
`cross_cm4.txt` with `-fstack-usage` first in `c_args` and `cpp_args`,
`CONFIG_USB_MSC` defined, `openrtx_mduv3x0p_mod`; the `.su` frames joined
with the direct calls of `arm-miosix-eabi-objdump -d -C`, deepest path
from `diskThreadFunc`. Indirect calls added by hand: littlefs's block
device calls (`lfs_bd_*`) to `bdRead`/`bdProg`/`bdErase`/`bdSync`, the
other littlefs indirect calls to every littlefs function whose address is
taken (an over-estimate), `nvm_read`/`write`/`erase` to the W25Qx ops and
the SPI calls to `spiStm32_transfer`. Left out: assert, the kernel's error
and first-use paths (`allocateIdleThread`, `reboot`), newlib leaves
without frames (`memcpy`, `memset`).

- Deepest: **1916 B**, a WRITE whose chunk needs a new directory:
  `diskThreadFunc` 24, `msc_dataOut` 48, `storeChunk` 104, `fs_mkdir` 16,
  `lfs_mkdir` 184, then the directory compact and relocation of littlefs
  (about 1300 B) down to `nvm_api_write` 48, `waitUntilReady` 32,
  `spiStm32_transfer` 12.
- The same script gives `log_flush` 1972 B (stage 2 had 1840 B with fewer
  callbacks followed), so it errs high.
- Plus the thread entry (8 B), the context saved on the stack
  (`CTXSAVE_ON_STACK`, 100 B) and the watermark (16 B): about 2 KB.
  3072 keeps the log thread's margin of half again.

## Radio checks for the USB disk (none run)

With a build that defines `CONFIG_USB_MSC`, on the MD-UV390 Plus 10 W:

1. Enumeration on Linux: `dmesg` shows a USB mass storage device with one
   LUN, `lsblk` the size chosen (2 MB by default); back to `ttyACM` after
   Back on the radio and after `eject`.
2. Enumeration on Windows (the disk reports bcdDevice 2.01, the serial
   port 2.00, with the same VID and PID): the disk appears and offers to
   format; the COM port comes back after Back.
3. FAT format from the PC (`mkfs.vfat`, and Windows' own format) and a
   `fsck.vfat -n` afterwards.
4. Copy a file of about the disk's size to it, eject, show the disk
   again, compare (`cmp`); `rtxctl.py df` before and after.
5. Eject from the PC: the radio leaves the screen by itself (within one
   status event) and the serial port comes back.
6. Power cut while writing (pull the battery during a copy): the volume
   still mounts, the disk shows again, `fsck.vfat` repairs at most the
   file being copied.
7. IRQ wakeup latency: the USB interrupt wakes the disk thread with
   `IRQwakeup()` and no forced reschedule, so it runs at the next tick.
   Measure the copy speed (`dd` of 1 MB both ways); if it is far below a
   few hundred KB/s, add a reschedule from the interrupt.
8. The heap while the disk is shown (`rtxctl memory` before and after):
   expected 4 KB chunk buffer + 3 KB stack more, back after Back.
9. Receive and transmit while the disk is shown (TX only with the user's
   approval): audio and modulation unaffected while the PC writes.

## Settings added in M11

All appended at the end of `settings_t`, strings at the end of every
language table (English, Spanish), in Settings > Radio:

| Field | Choices | Default |
|---|---|---|
| `log_flush_rx` | Off, On, at 50 / 75 / 90 % ring fill | Off |
| `log_period` | 1, 5, 15, 60 s | 5 s |
| `log_level` | Error, Warning, Info, Debug | Debug |
| `log_ring` | 1, 2, 4, 8 KB (next boot) | 2 KB |
| `usb_disk_size` | 1, 2, 4, 8 MB (a new disk) | 2 MB |

Kept fixed: `LFS_NAME_MAX` (in the superblock), the littlefs geometry and
the log file limit (32 KB, a change would need a rotation of old files),
and everything about migration and formatting (gated on the backup).

## For the storage branch (all storage onto the file system)

- Boot order today: `platform_init()` (NVM), `state_init()` (settings from
  the settings sector), then `fs_mount()`, then `cps_open()`. Settings read
  from a file need the mount moved before `state_init()`, with the
  settings defaults used when no volume is mounted.
- The fs API is general: small record files work as `cps_io_fs.c` does
  (open per call, `fs_seek`, fixed-size records). No raw flash region is
  reserved outside the volume.
- The inbox (`sms_history`, 0xF00000) stays in RAM while mounted.
- Appending strings shifts `PROMPT_VOICE_NAME` (NUM_VOICE_PROMPTS plus the
  string count): `voiceprompts.vpc` must be regenerated at the merge.
- The log thread must be added to the stack report (`rtxctl stacks`) when
  merged with the branch that has it.
- The TYT user database (DMR ID to name) is to be copied into a file on
  that branch; the migration of M11 leaves it behind.

## Stage 2

Decisions taken here (user answers 2026-12-24, and where they left it to
the session):

- Flash budget accepted; littlefs unchanged.
- Log flush in its own thread (`LOG_THREAD_STKSIZE` 3072): it sleeps on a
  condition until a line is written, waits the period (5 s), waits again
  while transmitting or (as `log_flush_rx` says) while the squelch is open,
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
  area 1, "External flash", a 16 MiB file (1 MiB in stage 1) that behaves as NOR flash (erase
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
- **Log flush** (stage 1: from the UI thread; stage 2: its own thread, see
  above); lines leave the ring only after the file is closed (committed).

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

Stage 1 questions were answered on 2026-12-24 ("Stage 2"); the stage 2
ones too:

1. `fs-format` skipping the backup check on the emulator: kept; `migrate`
   never skips it.
2. Flash compare: 32 places by default, `--full-compare` on `migrate` and
   `fs-format` reads it all (38 s on the emulator).
3. CPS_READ 0x59 and FS_UNMOUNT 0x5A are in 3.3a on `mduv3x0p-features`
   (`ebe3fb73`), copied here; 0x71-0x73 will be structured access over the
   CPS API, no clash.
4. littlefs asserts stay on on the radio: corruption must stay visible.
5. The TYT user database goes into a file on the storage branch.
6. Heap while mounted: a radio check (below).

## Radio checks (nothing was run on a radio)

- The heap while a volume is mounted (`rtxctl memory` before and after
  `fs-format`, and after a `put` and a `log`): expected about 8 KB more
  (caches 740 B, log ring 2 KB, log thread stack 3 KB, the larger UI and
  host link stacks).
- The stacks in use against the sizes above, once the stack report is
  merged.
- `migrate` on a real codeplug, and `restore` back to the TYT layout.

## Not done (later stages)

Power-cut injection tests (a test NVM device failing mid-write), the crash
report as the first log entry, modules writing to the log, mass storage
enabled in a build, any test on a radio (nothing was flashed).
