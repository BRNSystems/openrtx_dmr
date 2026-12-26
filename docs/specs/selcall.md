<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# 5-Tone Selcall

## Behaviour (stage 1: send)
In FM the radio sends its own 5-digit ID as a sequence of five audio tones,
the way 5-tone selective calling systems identify a caller (ANI):

- **PTT press:** the carrier comes up and the ID is sent first; the
  microphone joins when the last tone ends. Letting go of the PTT during
  the ID does not cut it.
- **PTT release:** the ID is sent with the carrier kept, before the roger
  beep (`roger-beep.md`) and the tone tail; PTT again cuts it.
- **Both:** at press and at release.

The TX timer or TX inhibit ending an over drops it at once, ID or not.

Stage 2 (not built): decode on the RX tap (Goertzel per standard tone),
show the caller's ID, and a "call" action that sends another station's ID.

## Standards
Tone per digit, Hz; R is the repeat tone, sent in place of a digit equal
to the tone sent before it: "11223" goes out as 1 R 2 R 3, "111" as
1 R 1. Values are the published standard tables (for instance the "Selective calling" article of
the English Wikipedia, which lists ZVEI1, CCIR and EEA); verify on the
radio with a decoder.

| Digit | ZVEI1 | CCIR / EEA |
|-------|-------|------------|
| 0     | 2400  | 1981       |
| 1     | 1060  | 1124       |
| 2     | 1160  | 1197       |
| 3     | 1270  | 1275       |
| 4     | 1400  | 1358       |
| 5     | 1530  | 1446       |
| 6     | 1670  | 1540       |
| 7     | 1830  | 1640       |
| 8     | 2000  | 1747       |
| 9     | 2200  | 1860       |
| R     | 2600  | 2110       |

Tone length: ZVEI1 70 ms, CCIR 100 ms, EEA 40 ms.

## Timing
OpMode_FM normally wakes every 30 ms. While a tone sequence plays (selcall
or roger beep) it sleeps only until the current note ends, so a 40 ms EEA
tone is 40 ms and not 30 or 60.

## Signal
The AT1846S tone generator, as for the roger beep: `radio_setTxBeep()` per
tone, `radio_endTxBeep()` at the end. At PTT press the audio path is set
up as for any over; the tone generator takes the TX source over the
microphone for the ID and hands it back after.

## Interfaces
- `core/selcall.h`: `selcall_note(standard, id, step, &note)` gives tone
  `step` of the ID (repeat tone applied), false past the fifth or at a
  character that is not a digit; `selcall_name()`.
- Settings (appended): `selcall_std` (Off, ZVEI1, CCIR, EEA), `selcall_when`
  (PTT press, release, both), `selcall_id` (5 digits, text, "00000" by
  default). Host link, CSV and help through the settings table.
- `rtxStatus_t`: `selcallStd`, `selcallWhen`, `selcallId[5]` under
  `CONFIG_SELCALL`.
- UI: Settings > Selcall, a settings list; the ID is typed on the keypad.

## Cost
About 1 KB of code, 8 bytes of settings, 7 bytes of rtx status.
