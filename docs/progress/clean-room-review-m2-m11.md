<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# clean-room-review-m2-m11

## Done
- Clean-room review of M2 to M11, fix-settings-storage and
  settings-candidates, plus the DCS commits outside the M1 range:
  [../reviews/m2-m11-clean-room.md](../reviews/m2-m11-clean-room.md).
- Rewrites: DCS Golay encoder (core), AT1846S CDCSS comment (drivers),
  SSTV `storePixel()` (protocols), PNG citation (scripts).
- `docs/reviews/m1-clean-room.md` brought over from `m1-clean-room-review`.

## In progress
- Nothing.

## Next step
- Coordinator: merge onto `mduv3x0p-features`.

## Decisions
- M8 method names shared with DB2OE kept: spec vocabulary, same project
  and licence, different signatures (report, M8).

## Radio checks
- None needed: behaviour unchanged, binary size unchanged.
