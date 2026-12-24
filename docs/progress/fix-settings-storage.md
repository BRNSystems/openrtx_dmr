<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Settings Storage Fixes (CS7000, Module17)

Branch `fix-settings-storage`, from `mduv3x0p` at `531c06de`. No hardware:
nothing flashed.

## Plan

1. core: `BUILD_ASSERT` (C99 compile-time assert) in `core/utils.h`.
2. drivers: eeep objects larger than one record (split + CRC).
3. nvmem: CS7000 settings through eeep objects, errors propagated.
4. nvmem: Mod17 block count from the struct size, safe flag scan.
5. nvmem: MDx compile-time check of the sector capacity.
6. test: eeep objects on a RAM NOR flash, flag scan.

## Why split, not widen

CS7000: settings_t (482 B) is stored as an eeep object (header with size
and CRC at 0x0002, data in 254 B records at 0x0003+, header written last).
Widening eeep's u8 record size would change the on-flash header and make
existing pages unreadable. Limit: 4 records, 1016 B (build-time checked).

## Done

- 368bf575 core: BUILD_ASSERT in core/utils.h.
- 6dc6857c drivers: eeep objects, -ENOENT, -ENOSPC after a swap.
- 8d8e01a8 nvmem: CS7000 settings as eeep object, errors propagated.
- 8708b67f nvmem: MDx build-time sector capacity checks (>= 64 blocks).
- 53a42adb nvmem: Mod17 block count from sizeof, bounded flag scan
  (block_flags.c), tests/unit/settings_storage.cpp ("Settings Storage
  Test"; it is in this commit, not a separate one).
- Built in the devcontainer: openrtx_linux + meson test (46/46 OK),
  openrtx_mod17, openrtx_cs7000, openrtx_mduv3x0p, openrtx_gd77 (cm4),
  openrtx_cs7000p (cm7). Build dirs build_linux_sf, build_cm4_sf,
  build_cm7_sf.
- GDx stores no settings (stubs return -1): no check needed. Linux check
  is left to m5-dual-watch, which adds one with its 1536 B partition.

## In progress

Mod17 warning `-Waddress-of-packed-member` at nvmem_Mod17.c:89
(blockFlags_count(memory->flags, ...)).

## Next step

In nvmem_Mod17.c drop `__attribute__((packed))` from memory_t (layout is
unchanged: 132 B header, packed dataBlock_t follows), include <stddef.h>,
add `BUILD_ASSERT(offsetof(memory_t, data) == ((1 + FLAG_WORDS) *
sizeof(uint32_t)), settingsLayoutUnchanged);`, rebuild openrtx_mod17,
commit as a fixup of 53a42adb. Then run scripts/clang_format.sh on the new
files (block_flags.c/.h, settings_storage.cpp), and optionally split the
tests out of 53a42adb. Nothing flashed: on-device checks are still to do
(CS7000: change a setting, reboot, it persists; Mod17: >300 saves, no
fault, settings persist).
