<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# SSTV Picture Saver

Branch `sstv-save`. Spec: [sstv-save.md](../specs/sstv-save.md). Nothing
flashed, nothing run on a radio.

## Done
- Picture files, the saver, settings SSTV Save and SSTV Keep, the saved
  pictures list, host link (SSTV ops extended, SAVE_STATUS), rtxctl
  (`sstv-list`, `sstv-save --saved`), enabled on MD-UV3x0.
- Rebased onto `mduv3x0p` after M13 (2026-12-24, night).

## Next step
- Delete from the radio's list: left to the file browser branch, which
  also gets the image viewer for these files.

## Radio checks
- Receive a picture with saving on; `rtxctl.py sstv-save --saved latest`.
- Keep 5 with 7 pictures received: the oldest two gone.
