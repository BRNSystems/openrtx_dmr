<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Report of each over

## Behaviour
"How do you hear me?": after a reception the radio tells how long it was, and
its average and strongest level. The numbers are those of the
[event log](event-log.md), which has them already: nothing is measured twice.

- **On the main screen**, a small line above the meter, on the line the TX
  status uses: `4.2 s avg -95 max -88 dBm`. It comes when the over has ended,
  1 s after the signal (the log waits that long for a fade to pass), and stays
  for the time set, until the next over ends, or until the radio transmits.
- **Tools > More tools > Over reports** lists the last 24 receptions with
  their time, length and average. Enter shows one: station, frequency, mode,
  length, average, strongest level and how far they are apart. A difference
  above 10 dB is a station that fades or moves.
- An over shorter than 0.5 s is not in the log and has no report. In DMR the
  average is stored in steps of 2 dB, 12 dB below the strongest at most.

| Key | Menu | Values | Default |
|---|---|---|---|
| `over_report` | More tools > Settings > Over report | Off, 5 s, 10 s, Next over | 5 s |

It needs the event log (`event_log`, on as delivered).

## Interfaces
- `core/over_report.h`: the texts, from an `eventRecord`; no state.
- `ui/default/ui_overreport.c`: `_ui_overReportTick()`, called at each pass of
  the UI thread, compares `eventlog_appended()` with the last look;
  `_ui_overReportLine()` gives the line to the main screen; the field tool.
- Host link: `rtxctl.py events watch` prints both levels of each over.
- Scripts: the event `over`: `$event.value` is the length in tenths of a
  second, `$event.rssi` the strongest level, `$event.text` the line and
  `$event.from` who it was, if known.

## Edge cases
- The event log off, or its queue full: no report.
- Two records at once (a message ends an over): the newest reception among the
  records since the last look counts.
- The line of the TX status and the notice of the USB sound come first.

## Tests
`tests/unit/over_report.cpp`: the texts; the screens in the emulator. Radio: a
transmitter at two distances, compared with the meter.

## Isolation
`CONFIG_OVER_REPORT`, needs `CONFIG_EVENT_LOG` and `CONFIG_FIELD_TOOLS`.
