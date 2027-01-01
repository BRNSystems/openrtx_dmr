<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# All Storage on the File System

Branch `storage-to-fs`, from `mduv3x0p-features` at `ead6c73c`. Spec:
[storage-on-fs.md](../specs/storage-on-fs.md). Nothing flashed, nothing
run on a radio.

## Done

- Spec.
- `posixFlash_cutAfter()`: power cuts of the emulated NOR flash (tests).
- `fs_generation()`, `crc_ccittUpdate()`.
- Settings and VFO in `/sys/settings.bin` (`CONFIG_SETTINGS_FILE`, Linux and
  MD-UV3x0), boot order: mount before `state_init()`, unmount after
  `state_terminate()`.
- Inbox in `/sms/inbox/NN` (`CONFIG_SMS_FILE`, MD-UV3x0).

- User database (`CONFIG_USER_DB`), caller shown on the main screen,
  `rtxctl.py userdb-build` and `userdb-import`.
- Rebased onto `mduv3x0p` after MTP and M12 (2026-12-24, night): the USB
  disk parts dropped, the host link tutorial section is now 2.14a.

## Next step

Radio checks; the UI thread's stack after saves and lookups
(`rtxctl.py stacks`) can only be measured there.

## Decisions

- Without a volume the settings go to the MCU sector as before (a radio on
  the TYT layout keeps its settings); with one the sector is only read.
- A settings file that fails its checks is renamed `settings.bad`.
- The inbox store is chosen at boot (volume mounted or not).

## Radio checks

See the spec, "Radio checks". None run.
