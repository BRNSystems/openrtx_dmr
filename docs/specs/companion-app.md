<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Companion app

A graphical client of the host link (`core/hostlink.h`), in
`scripts/companion/`: a static web app, vanilla ES modules, no build step and
no network dependency. It adds no firmware command; it speaks what
`scripts/rtxctl.py` speaks.

## Behaviour

One UI, two transports, both carrying the raw SLIP stream of the host link, so
the framing, commands and events live once, in `hostlink.js`:

- Browser: Web Serial (Chrome, Edge) on the radio's USB serial port. WebUSB
  cannot be used: it needs to claim the CDC-ACM interface, which the OS
  serial driver holds.
- "Native": `rtxctl.py serve` serves the app on 127.0.0.1 and bridges a
  WebSocket to the serial port or to the emulator's pseudo-terminal. Works in
  any browser; `--app` opens it as an app window.

Screens: status dashboard and controls, screen mirror with keypad, settings
editor (from the comments of `settings.ini`), file manager and recordings,
codeplug tables (CSV), event log / trace / memory / band scope, audio panel
(the radio's USB sound card through WebAudio), PTT.

## Interfaces

- Bridge: `GET /ws`, WebSocket, binary messages both ways, as the port's
  bytes. One client at a time (409 otherwise); the Origin must be the
  server's own. When the client goes, the bridge itself sends events off and
  PTT off to the radio.
- `GET /api/info`: JSON with the port path.

## Edge cases

- PTT is hidden behind "Allow transmit", off on every load; held with a 1 s
  keepalive, released on mouse-up, blur, page hide and disconnect.
- Bridge binds 127.0.0.1 only.
- A radio without a file system: the file-based screens show the error.

## Tests

`scripts/test_companion.py` (WebSocket framing, bridge against a pty),
`scripts/companion/test/hostlink.test.mjs` (node: frames against the vectors
of `test_rtxctl.py`).

## Isolation

Scripts and docs only; no firmware change.

## Open

Audio over the host link (8 kHz) is separate from the USB sound card used by
the Audio panel.
