<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Missed calls

Calls to this radio alone that nobody answered, with their recording: a small
answering machine (`CONFIG_MISSED_CALLS`, needs the event log and the voice
recorder). It only listens; it never answers a call by itself.

## Behaviour

- A **call to this radio**: a private DMR call to the own ID, or an M17
  transmission to the own callsign. Groups, ALL, FM and System Fusion have no
  single addressee and do not count. The radio must have received it: right
  channel, slot, colour code or CAN.
- **Answered**: a transmission of 1 s or longer in the same mode within 60 s
  after it. Shorter ones are acknowledgements sent by the radio itself. A
  call within 60 s after an own transmission belongs to that conversation, so
  the last words of the other station are not a missed call.
- Overs of the same caller within the 60 s are one call; the longest one gives
  the length and the recording. When somebody else calls meanwhile the first
  call is missed at once.
- The last 16 calls are kept in `/log/missed.bin` and survive a restart. A call
  still waiting for its 60 s when the radio is switched off is lost.
- The main screen shows "2 missed" in the top bar, in turns with the clock,
  until the list was opened and left.
- Menu > Tools > More tools > Missed calls: caller and time, `*` for new ones.
  Enter shows one, Enter again plays the recording, 9 deletes the entry (the
  recording stays in `/rec`).

`rec_missed`: Off; List (as delivered), with the recording if the automatic
recording made one; Record, which also records every call to this radio
whatever the automatic recording is set to. The event log must be on.

## The recording

The recorder gets a new flag with the frames, `REC_FLAG_OWN` (bit 4 of the
flags in the file): a call to this radio alone. The list remembers the name of
the automatic recording made last when the over ends, and looks at the flag in
the file before it keeps the name. By then, 60 s later, the file is closed.

## File

Records of 52 bytes, little endian, newest first: start (u32, UTC seconds since
2000, 0 unknown), length of the longest over (u16, 0.1 s), mode (u8), overs
(u8), caller (10 bytes), recording (32 bytes), seen (u8), reserved (u8).

## Code and tests

`core/missed_calls.h` the rules and the file, `ui_missed.c` the watch in the UI
thread and the screens. Heap: 156 bytes from boot on, 0.9 KB while the list is
open or written. `tests/unit/missed_calls.cpp`. In the emulator with calls put
in the event log. **Not tested on the radio**, nor the recording.
