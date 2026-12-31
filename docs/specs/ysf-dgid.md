<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# System Fusion: DG-ID and callsign data

Source: Yaesu, Amateur Radio Digital Standards, revision 1.02 of 2015-07-29
(https://www.rcqsl.com/manuals/78.pdf), 4.2.1 and 4.2.2.

- Table 4-1: the last octet of the FICH is the SQL type (0: SQL code enabled)
  and a 7-bit SQL code, 1 to 126. Radios call it DG-ID and use 0 to 99. The
  document knows it as a squelch code only; that repeaters choose a room by it
  is from their manuals.
- Table 4-2: CSD1 is destination (or group name) and source, CSD2 the DownLink
  and UpLink callsigns of the repeater or VoIP station, CSD3 IDs. Header and
  terminator carry CSD1 and CSD2.
- Table 4-4, V/D mode type 2: frame 0 destination, 1 source, 2 DownLink, 3
  UpLink, 4 and 5 IDs, 6 and 7 data.

## Behaviour

- Shown during a call: caller; destination, `via` the DownLink callsign if
  there is one, and the DG-ID.
- `ysf_dgid_tx` (default 0) is sent in every frame of a call.
- `ysf_dgid_rx` (default 0): not 0, only calls with that DG-ID are played and
  shown; 0 plays all. Each frame is judged by its own FICH.

Not done, because the document does not describe them: Wires-X commands, room
lists, and the position in the data frames (it gives the frames, not their
contents).

## Tests

`tests/unit/ysf_frame.cpp`. The mode needs the audio modification; with Yaesu
radios: open.
