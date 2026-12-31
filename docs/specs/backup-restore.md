<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Backup and Restore

## Behaviour
Before any firmware change the user can save, from the PC, everything that
cannot be rebuilt: the 16 MB SPI flash (TYT codeplug, user-ID database,
inbox), the security registers holding the factory calibration and the
hardware information, and the internal-flash settings sector. A restore
writes back the SPI flash only: the security register driver has no write
operation (`W25Qx_secReg_ops`), so the calibration cannot be overwritten by
mistake, and the settings sector is written only by the settings code. A
manifest records each area's name, size and SHA-256, the radio name and the
firmware version.

## Interfaces
- The backup works on the target's NVM table (`interfaces/nvmem.h`,
  `nvmTab`), not on chip drivers, so every target with a host link gets it.
  The MDx table gains two read-only areas: security register 3 ("Hw info")
  and the settings sector ("Settings"; not on the MD-UV3x0, whose settings
  are files of the volume).
- Host link commands (`core/hostlink.h`): area info (name, size, erase unit,
  writable), read (up to 512 bytes), erase (whole erase units), write (up to
  256 bytes). Erase and write are refused while transmitting.
- A memory command reports heap size, free heap now and the lowest free heap
  since boot, for the M1 heap measurement.
- `scripts/rtxctl.py nvm` lists the areas; `backup <dir>`; `restore <dir>
  <area> --yes` erases, writes and reads back one area, a sector at a time,
  skipping sectors that already match; `memory`.
- Output: one `<n>-<name>.bin` per area and `manifest.json`.

## Hardware facts
- SPI NOR 16 MB; calibration in security registers 1 and 2 (RF
  `hardware-mduv380.md` 8). Our reader: `nvmem_MDx.c`,
  `calibInfo_MDx.h`.
- Upstream `core/backup.c` already backs up over xmodem from a menu.

## Edge cases
- No TX while a backup or restore runs (`txDisable`).
- A write interrupted by a USB drop leaves a sector erased: restore resumes
  by sector and verifies.
- Restoring another radio's backup: refused when the manifest's radio name
  or area size differs from the radio's, unless forced.
- After a restore the radio is rebooted: the inbox and codeplug code cache
  what they read at boot.

## Tests
- Host: manifest round trip; CRC mismatch refused; sector arithmetic.
- Linux emulator: back up and restore its NVM file area through
  `/tmp/openrtx_hostlink`.
- Radio: backup twice and compare byte for byte; restore the external flash
  only with the user's approval.

## Isolation
No flag: the commands are part of the host link, which every target with
one builds (AGENTS.md: a module is not wrapped in `#ifdef`). Module
`core/hostlink_nvm.c`; commits: drivers (NVM areas), core (commands),
scripts, docs. Rollback: revert the commits.

## Open
Size of a full read over USB CDC at the current link speed (≈ 16 MB:
minutes, estimate).
