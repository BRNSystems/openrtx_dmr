<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Progress: config-files

Branch `config` from `mduv3x0p`, worktree `.claude/worktrees/config`.
Spec: `docs/specs/config-files.md`. Replaces the binary stores of the
parked `hostlink-completion` branch; its settings table and CPS slot and
zone writes are kept.

## Done
- settings.ini: sections, help comments, load, save, reload over the host
  link, rtxctl `config`. Unit tests; checked in the emulator.
- channels.csv, contacts.csv, zones.csv and README.txt: export, import
  (mirror or merge), USB Files sync, host link ops, rtxctl. Unit tests on
  the Linux codeplug; host link ops checked in the emulator (its codeplug
  is empty, so the record changes are covered by the unit tests only).

## Next step
- Merge into mduv3x0p.

## Radio checks (each needs the user's approval)
- None run. To do: first boot writes /config/settings.ini; an edit of
  settings.ini and of channels.csv through USB Files applies on exit;
  zones that grow on the native MD-UV3x0 codeplug.
