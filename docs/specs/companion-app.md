<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Companion app

A graphical client of the host link (`core/hostlink.h`), in
`scripts/companion/`: a static web app, vanilla ES modules, no build step and
no network dependency. It speaks what `scripts/rtxctl.py` speaks, and prefers
the files of the radio's volume to new commands.

## Behaviour

One UI, two transports, both carrying the raw SLIP stream of the host link, so
the framing, commands and events live once, in `hostlink.js`:

- Browser: Web Serial (Chrome, Edge) on the radio's USB serial port. WebUSB
  cannot be used: it needs to claim the CDC-ACM interface, which the OS
  serial driver holds.
- "Native": `rtxctl.py serve` serves the app on 127.0.0.1 and bridges a
  WebSocket to the serial port, to the emulator's pseudo-terminal, or with
  `-p udp` to a radio in USB Network mode. Works in any browser; `--app`
  opens it as an app window.

| Page | What | Where it is on the radio |
|---|---|---|
| Status | state, tuning, channel by number, repeater shift, M17 | commands |
| Screen | mirror and keypad | events, commands |
| Messages | inbox, sent, compose in every kind, contacts, quick texts | `/sms/inbox`, `/msg` |
| Codeplug | channels, contacts and talk groups, zones, M17 destinations, RICs, waypoints, repeaters, remotes, scan lists, group lists | CSV of `/config`, files |
| Heard | event log with filters, last heard, APRS stations and waypoints on a polar plot, sensors, balloons, warnings, pages | log, AX.25 frames, files |
| Receive | band scope, scan, dual watch, fox hunt, signal over time | events, `/signal` |
| Pictures | SSTV gallery, picture being received, sending one, screenshot | `/sstv`, commands |
| Recordings | recorder, playing, sending on the air | `/rec` |
| Scripts | list, run, stop, output, editor, console | `/scripts`, commands |
| Satellites | elements on the radio, passes over a place | `/sat` |
| Files, Transfer | the volume; files and zones to another radio | commands |
| Settings | from the comments of `settings.ini` | the file, commands |
| Audio | the USB sound card through WebAudio | - |
| Service | backup and restore, voice files, user database, logs, stacks, memory, crash, addresses, how to update | files, commands |

Only in `rtxctl.py`, as they need the PC's network, other programs or care:
KISS TNC, tunnel, `nc`, web by radio, spy, DMR data bursts, writing memory
images, the bootloader, C6000 registers.

### Tables

Every table is a CSV in memory: edit in place, filter, add, delete, CSV out
and in. A column may have choices or a check; a cell that fails is marked, and
the table is not written. Codeplug tables go through CONFIG export and import,
which answer the first line refused; the others are the file itself.

### Console

A line is a script of one command, written as `/scripts/console.rtx` and
started. The output of scripts is shown under it. It is the command line of
the radio's scripts (`docs/specs/automation.md`), so all its commands work.

### Backup

- Files: a tar archive of the volume, restored file by file as chosen. It may
  hold the keys, the PIN hash and the messages: the page says so.
- Memory images: a tar with the layout of `rtxctl.py backup` (`manifest.json`
  with SHA-256, one file for each area). Writing them back can brick a radio:
  only `rtxctl.py restore` does.

### Satellites

The page computes passes itself from the element files, with the SGP4 of
Spacetrack Report No. 3 as in `core/sgp4.c`; the tests compare both with the
printed results of the report. Nothing is downloaded: the elements are a file
the user picks.

## What transmits

- "Allow transmit" is off at every load. Without it `Link.command()` refuses
  every command that transmits (`transmits()` in `hostlink.js`), whichever
  page asks: a message, PTT, a picture, a recording, a file, an M17 link
  command sent now, a socket. Such a command is sent once, never repeated.
- Before a message, picture, recording or file goes out, the page shows what,
  to whom, on which frequency, in which mode and with what power, and asks.
- PTT is held with a 1 s keepalive, released on mouse-up, blur, page hide and
  disconnect.
- Scripts transmit only where the radio's setting allows it; then starting
  one needs the switch too, and turning it off stops the scripts started here.
- Keys pressed in the screen mirror work the radio, as its own keys do. That
  can transmit without the switch: the page says so.

## Interfaces

- Bridge: `GET /ws`, WebSocket, binary messages both ways, as the port's
  bytes. One client at a time (409 otherwise). When the client goes, the
  bridge itself sends PTT, events and AX.25 frames off to the radio.
- `GET /api/info`: JSON with the port path, and `error` when it did not open.
- Protection from other web pages: the Origin must be the server's own, and
  the Host an address, `localhost` or the `--host` name, else 403: a name
  that resolves to this PC is refused (DNS rebinding). The Content Security
  Policy lets the page load and reach nothing but its server, and no page may
  show it in a frame.
- USB network: the bridge asks for the network password once, at its start
  (or takes `OPENRTX_PASSWORD`, `OPENRTX_PASSWORD_FILE`), never the page. A
  radio reached by radio is refused: every question would transmit.

## Edge cases

- All text from the radio or the air becomes text nodes, never HTML.
- Bridge binds 127.0.0.1 only, unless told otherwise.
- A radio without a file system: the file-based pages show the error.
- Firmware without a command: the page shows "not supported by this radio".
- What the page sends is not in the radio's history, which keeps what its own
  menu sends: the page lists it until it is closed, without confirmation.
- A channel by number and a scan need the radio's main screen, with a channel
  or the VFO: the page says so when refused.
- A picture is scaled to the size of its mode, at most 320x256.

## Tests

`scripts/test_companion.py`: WebSocket framing, the bridge against a fake
port, and `scripts/companion/test/*.test.mjs` under node: frames against the
vectors of `test_rtxctl.py`, message payloads and limits, inbox files, APRS
positions, bitmaps, archives, the user database, SGP4.

## Isolation

Scripts and docs; in the firmware only mesh messages over the host link
(`docs/specs/mesh-messaging.md`).

## Open

Audio over the host link (8 kHz) is separate from the USB sound card used by
the Audio panel; the page does not play it.
