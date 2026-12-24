<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Progress: mtp

Branch `mtp` from `mduv3x0p` at `1f6d02ad` (USB mass storage reverted),
worktree `.claude/worktrees/mtp`. Spec: `docs/specs/mtp.md`.

Baseline (`1f6d02ad`): `openrtx_mduv3x0p_mod` text 494 932 / data 2 248 /
bss 75 816.

## Done
- docs: spec `docs/specs/mtp.md`; flash-files.md "Mass storage" replaced by
  a pointer; MDUV380_PROGRESS.md open question 3; work plan.

## In progress
- core: `core/mtp.c` and its test.

## Next step
- driver `usb_mtp.cpp`, ui entry, flag on MD-UV3x0, stack measurement.

## Decisions
- No Microsoft OS descriptor: Windows' in-box MTP driver matches the still
  image class (06/01/01); a distinct USB serial number in MTP mode keeps
  Windows from reusing the serial port's driver binding.
- Object handles: a heap table of entries (parent, type, name), filled per
  listed folder, refreshed at each listing; no path hashing.
- No events sent; no GetObjectPropList.

## Radio checks
See `docs/specs/mtp.md` "Radio checks"; none done, each needs approval.
