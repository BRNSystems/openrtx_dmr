<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# APRS Mic-E Decoding

## Behaviour
Kenwood, Yaesu and most handheld APRS radios send their position in the
Mic-E format, which the station list did not decode. A Mic-E report now
gives a position (distance and bearing in the APRS station list) and a
comment made of its message, the speed and course when moving, and its
status text: `En Route 20kn 251 hi`.

## Format (APRS 1.0.1, chapter 10)
- **Destination callsign**, six characters: the latitude digits DDMMHH,
  and in the character ranges three message bits (characters 1-3), North
  (4), the +100 longitude offset (5) and West (6). `0`-`9` and `L` are
  bit 0, `P`-`Y` and `Z` bit 1, `A`-`J` and `K` a custom bit 1; `K`, `L`
  and `Z` are an ambiguous digit, read as 0.
- **Information field**: data type `` ` `` or `'`, then longitude degrees,
  minutes and hundredths, speed and course (SP, DC, SE), each byte plus
  28, the symbol code and the symbol table. Degrees 180-189 are 100-109,
  190-199 are 0-9; minutes from 60 are 0-9; speed is SP × 10 + DC / 10
  knots (from 800 less 800), course (DC mod 10) × 100 + SE degrees (from
  400 less 400).
- **Status text**: an optional Kenwood type byte (`>` or `]`), an optional
  altitude (three base-91 digits and `}`, metres plus 10000), then text.
- **Messages**: bits 111 to 001 are M0-M6 (Off Duty, En Route, In
  Service, Returning, Committed, Special, Priority) or C0-C6 when custom;
  000 is Emergency; standard and custom bits mixed are Unknown.

## Interfaces
`protocols/data/aprs.h`: `aprs_decode_mice(destination, information,
length, &report)` and `aprs_mice_message_name()`; `OpMode_APRS::
reportStation()` takes the destination address too. Telemetry in the
status text is not decoded.
