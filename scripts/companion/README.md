<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# OpenRTX companion

A GUI for the radio's host link (`openrtx/include/core/hostlink.h`), the same
commands as `scripts/rtxctl.py`, as a static web app: no build step, no
dependencies, works offline. Its design is in
[companion-app.md](../../docs/specs/companion-app.md).

## Starting it

- **Native, any browser:** `python3 scripts/rtxctl.py serve [--app]`
  serves this folder on http://127.0.0.1:8080 and bridges the page to the
  radio's serial port (or to the emulator's `/tmp/openrtx_hostlink`).
  `--app` opens it in its own window where Chromium is installed.
- **Browser only, Chrome or Edge:** serve this folder over http (for
  example `python3 -m http.server -d scripts/companion`) and connect with
  Web Serial. WebUSB cannot claim the CDC-ACM port while the operating
  system's serial driver owns it, so the page uses Web Serial.

## What it does

- **Status:** mode, frequencies, RSSI, power; set them, a channel by number,
  the repeater shift, and M17 destination and reflector.
- **Screen:** mirror with a clickable keypad, keyboard shortcuts, PNG.
- **Messages:** inbox and sent by kind, writing in every kind the radio sends
  with its limits checked, contacts, quick texts.
- **Codeplug:** channels, contacts and talk groups, zones, scan and group
  lists, M17 destinations, pager RICs, waypoints, repeaters, remotes: edited
  in tables, with CSV in and out.
- **Heard:** event log with filters, last heard, APRS stations, waypoints and
  balloons drawn by direction and distance, sensors, pages, warnings.
- **Receive:** band scope with waterfall, scan, dual watch, fox hunt, signal
  over time and the coverage survey.
- **Pictures:** gallery of `/sstv`, the picture being received, sending one
  scaled in the page.
- **Recordings:** record, play here or on the radio, save, transmit.
- **Scripts:** start, stop, at power-on, output, editor, a command line.
- **Satellites:** elements from a file you have, passes over your place.
- **Files, Transfer:** the radio's file system; files and zones to another
  radio over DMR.
- **Settings:** every setting by section, with its help and choices.
- **Audio:** the radio's USB sound card (level, waterfall, record, play).
- **Service:** backup of files and memory, restore of files, voice files,
  user database, logs, memory, crash report, how to update the firmware.

What transmits is behind "Allow transmit", off at every load. Then the page
shows what goes out, to whom, on which frequency, in which mode and with what
power, before it does. Turning the switch off stops it, except a message or
picture already handed to the radio. Keys pressed on the page Screen work the
radio as its own do, also without the switch.

## Connection

`-p PORT` chooses the serial port. `-p udp` before `serve` uses a radio in USB
Network mode; the password is asked for in the terminal, or taken from
`OPENRTX_PASSWORD`. The server answers only this PC and only to its own page.

## Open

- Tried against the emulator only, which has no DMR, APRS, OOK, sondes or
  SSTV reception: those pages were drawn with made-up data.
- What is sent from the page is not in the radio's own list of messages.

## Tests

`python3 scripts/test_companion.py`: the bridge, and the modules of the page
under node when node is installed. `scripts/build_all.sh` runs it.
