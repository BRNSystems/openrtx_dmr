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

- Status: mode, frequencies, RSSI, squelch, power, bandwidth; set them.
- Screen mirror with a clickable keypad and keyboard shortcuts.
- Settings editor: every setting by section, with its help and choices.
- Files: the radio's file system, upload by drag and drop, download.
- Tools: event log, trace, memory, band scope.
- Audio: listen to the radio's USB sound card (level, waterfall, record),
  play a file, a tone or the PC microphone into it, and quick switches for
  `usb_sound` and `usb_sound_tx`.
- PTT, with a keepalive, released on mouse-up, blur or disconnect. It is
  hidden behind "Allow transmit", off at every load; "Send file" holds
  the PTT while a file plays into the sound card.

## Open

- Codeplug tables: a refused row is skipped and the toast shows the
  radio's reason (the column and its value). Tested on the radio with
  rtxctl; not yet through the page itself.
- Recordings playback and "Send file" are not tested on a radio.

## Tests

`python3 scripts/test_companion.py`: the bridge, and the protocol module
under node when node is installed. `scripts/build_all.sh` runs it.
