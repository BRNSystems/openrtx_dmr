<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M17 Extras

## Behaviour
- **Destinations:** two lists (reflectors with module, stations), pick one
  as destination; link, unlink, ECHO and INFO sent as the M17 reflector
  commands in the destination field; save a station from Last Heard.
- **BERT:** transmit and receive the M17 spec bit error test; a test page
  counts errors.
- **Channel-busy wait** before a packet (message) TX.

## Interfaces
Settings (appended) or SPI flash for the lists; `protocols/M17` BERT frame
type; ui.

## Hardware facts
None new. DB2OE README "Features of this fork" M17 lists the behaviour.

## Tests
Host: BERT pattern generator and checker. Radio: ECHO via a reflector.

## Isolation
`CONFIG_M17_DEST`, `CONFIG_M17_BERT`.
