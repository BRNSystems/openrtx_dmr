<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# 5-Tone Selcall

## Behaviour (stage 1: send)
In FM the radio sends its own 5-digit ID as a sequence of five audio tones,
the way 5-tone selective calling systems identify a caller (ANI):

- **PTT press:** the carrier comes up and, 200 ms later, the ID is sent; a
  receiver needs 40 to 80 ms to settle and would miss the first tone. The
  microphone joins when the last tone ends. Letting go of the PTT during
  the ID does not cut it.
- **PTT release:** the ID is sent with the carrier kept, before the roger
  beep (`roger-beep.md`) and the tone tail; PTT again cuts it.
- **Both:** at press and at release.

The TX timer or TX inhibit ending an over drops it at once, ID or not.

"Never" sends nothing: the standard is then for receiving only.

## Behaviour (stage 2: show callers)
With `selcall_rx` (Settings > Selcall > Show callers, off by default) and a
standard set, FM receive audio is searched for IDs of that standard:

- The main screen shows `FM ID 12345` in place of the tones of the channel,
  during the over and 10 s after it, until another over starts (a signal
  after 1 s without one) or the radio transmits.
- The ID is the source of the over in the event log and in Last heard; one
  sent at PTT release is still taken in the hold time of the log.

The own ID can open the squelch: code-squelch.md.

## Calling a station
Messages > New Message, kind *5-tone call*, text the 5 digits; `rtxctl.py
selcall 12345`; in scripts `selcall 12345`. The CW mode sends half a second of
silence, in which the other receiver opens, then the ID in the standard
`selcall_std`. With the standard Off, or anything but 5 digits, nothing is sent.
Like every message it needs no PTT and keeps to the limits of `tx_own`.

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

## Decoder
`core/SelcallDecoder.hpp`, on 8 kHz audio: every 10 ms the strongest of the
11 tones in the last 20 ms (Goertzel). It counts when the block is above an
RMS of 200 and 36 % of its power is in the tone. A tone is a digit when it
was found for half to one and a half times its length; five digits, then no
tone, are an ID. A sixth tone, a repeat tone first or a wrong length start
over. Tested at 1 % off in pitch, 10 % in length and 10 dB S/N; nothing found
in a minute of noise, a minute of voice-like sound and 1000 random tones.

`core/fm_rxid.h` gives it the audio: an audio loop (`core/audio_loop.h`) of
its own on the received audio, squelch open or not, because the ID starts
with the carrier. That loop has the lowest priority: the recorder and the
USB sound card take it over, and the decoder then listens to theirs
(`audioLoop_setListener()`). Not while the recorder writes Codec2 or AMBE,
which do not use the loop; an ID may also be lost in the 20 to 60 ms in which
the loop changes hands as the squelch opens (automatic recording).

## Interfaces
- `core/selcall.h`: `selcall_note(standard, id, step, &note)` gives tone
  `step` of the ID (repeat tone applied), false past the fifth or at a
  character that is not a digit; `selcall_name()`.
- Settings (appended): `selcall_std` (Off, ZVEI1, CCIR, EEA), `selcall_when`
  (PTT press, release, both, never), `selcall_rx`, `selcall_id` (5 digits, text, "00000" by
  default). Host link, CSV and help through the settings table.
- `rtxStatus_t`: `selcallStd`, `selcallWhen`, `selcallId[5]` under
  `CONFIG_SELCALL`.
- UI: Settings > Selcall, a settings list; the ID is typed on the keypad.

## Cost
Sending: about 1 KB of code, 8 bytes of settings, 7 bytes of rtx status.
Showing callers: 7.8 KB of heap while on in FM (measured), none otherwise;
about 1 % of the CPU by estimate.
