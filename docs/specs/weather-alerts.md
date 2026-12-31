<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Weather Alerts (SAME)

NOAA Weather Radio, 162.400 to 162.550 MHz FM, sends a short burst of data
before a warning is read out: Specific Area Message Encoding. The radio reads
it while it receives FM.

## Behaviour

- Setting `same_rx` (Settings > Selcall > Warnings): Off (default), Warnings,
  All. "Warnings" leaves out the tests and the notes to the stations: RWT, RMT,
  NPT, DMO, ADR, NMN.
- An alert is a received message: on the screen, in the inbox and in the event
  log, of the kind "Warning" ("weather" for scripts), from the sender in the header. Text:
  `Tornado Warning: OH173 OH051 OH069NW, 0:30 from 18:29 UTC`: the event, the
  places, how long it holds and since when.
- A place is the state and the number of the county (ANSI INCITS 31, FIPS),
  with the part of the county if one is named. The names of the 3200 counties
  are not on the radio. Places that do not fit are counted: `+5`.
- The same header is shown once, until FM is left or the setting changes.
- Any FM channel, squelch open or not, stock radios too (300 to 3000 Hz is
  enough). About 1 KB of heap while in FM.
- Setting `same_places` (Warn counties): only alerts for these places. Five
  digits each, state and county (FIPS); two digits or the county 000 are the
  whole state; other characters may stand between them. Six counties fit without
  any. On the radio the digits are typed one after the other. Empty, or nothing
  readable: all places. An alert for a whole state or the whole country counts
  for its counties, and one received with possible errors (`? `) always counts:
  a wrong digit must not hide a warning.
- Setting `same_sound` (Warn sound): Off, Beeps (three, default), Siren 10 s.
  With the volume of the other beeps. Only for alerts that are shown.
- Not built: opening the speaker for the spoken warning.
- Canada used the same signal on the same frequencies. The page of the service
  says it is no longer in service
  (<https://www.canada.ca/en/environment-climate-change/services/weatheradio.html>,
  read 2026-12-31). Its place codes are not in the table: they would be shown
  as numbers, or as a wrong state.

## Sources

- NWS Instruction 10-1712, 20 April 2022, appendix A,
  <https://www.weather.gov/media/directives/010_pdfs/pd01017012curr.pdf>.
- 47 CFR 11.31, event, originator and state codes,
  <https://www.law.cornell.edu/cfr/text/47/11.31>.

## Signal

AFSK at 520.83 bit/s (1.92 ms a bit), continuous phase: 1 is 2083.3 Hz, 0 is
1562.5 Hz. ASCII, 8 bits a character, low bit first, the high bit 0, no start or
stop bits. 16 bytes AB, then the header:

`ZCZC-ORG-EEE-PSSCCC-PSSCCC+TTTT-JJJHHMM-LLLLLLLL-`

| | |
|---|---|
| ORG | EAS, CIV, WXR, PEP; others are refused |
| EEE | event |
| PSSCCC | place, 1 to 31: part of the county, state, county; CCC 000 the whole state, 000000 the whole country |
| TTTT | hours and minutes it holds |
| JJJHHMM | day of the year and time it was sent, UTC |
| LLLLLLLL | sender |

It is sent three times, a second apart. The end of the message, `NNNN`, is
ignored.

## Receiver

- 8 kHz audio of the FM listener (`core/fm_rxid.h`). Two sliding filters of one
  bit, one per tone; the stronger one is the bit. A phase-locked loop on the
  changes finds the middle of the bits.
- A header starts at `ZCZC` with at most two wrong bits.
- There is no checksum. An alert counts when two headers are the same, or when
  the majority of each bit of three gives a valid one. If neither happens
  within 7 s, a single valid header is shown with `? ` before it.
