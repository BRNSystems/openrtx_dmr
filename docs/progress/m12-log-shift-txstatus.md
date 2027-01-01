<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M12: event log, repeater shift, TX status

## Done
- Specs (event-log, repeater-shift, tx-status).
- core: bandplan, eventlog, settings byte, eventlog flush from log thread.
- rtx: overlog tracker.
- ui: repeater shift key, auto shift, Shift Region / Auto Shift settings.

- ui: TX status line and TX timer, Event log setting, Last Heard screen.
- Host link 0x66 LOG, 0x67 SHIFT (TX_STATUS op), event 0x4A;
  `rtxctl.py events`, `rtxctl.py shift`; enabled on MD-UV3x0.
- Rebased onto `mduv3x0p` at `01f34661` (after MTP), voice prompts synced.

## Next step
- Radio checks below, then a clean-room comparison session.

## Decisions

## Decisions made in the single-session finish (2026-12-24)
- The log subcommand of rtxctl.py was taken (text log): the event log is
  `rtxctl.py events`, as the spec's test line already said.
- LOG READ: at most 15 records per command (481 B response).

## Radio checks
- 100 overs, read back with `rtxctl.py events`; Last Heard after a restart.
- TX status values against a meter (power, voltage), time against a watch.
- Shift key and auto shift on 2 m and 70 cm repeaters of the region set.
