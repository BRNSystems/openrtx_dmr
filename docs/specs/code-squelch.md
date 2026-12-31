<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Code squelch and DTMF reception in FM

## DTMF reception
`core/DtmfDecoder.hpp` finds the digits of ITU-T Q.23 (697, 770, 852, 941 Hz
with 1209, 1336, 1477, 1633 Hz) in the received audio at 8 kHz:

- Every 10 ms the last 30 ms are looked at, with a Hann window and a Goertzel
  filter for each tone. The window keeps a tone 1.5 % off, which a sender may
  be, inside its filter; 3.5 % off is no digit.
- A pair counts when each tone leads its group by 7 dB, the two differ by at
  most 10 dB, and together they have 62 % of the power. The last one keeps
  speech from being taken for digits.
- Three looks in a row with the same pair are a digit, two without it end it.
- Digits less than 2 s apart belong together; the last 11 are kept.

Measured with made-up audio: every digit of 40 ms and longer, and at 6 dB
signal to noise; no false digit in 30 minutes of noise, 3 in 10 minutes of
artificial vowels.

With `dtmf_rx` the digits are shown on the main screen and logged like a 5-tone
ID (selcall.md).

## Code squelch
With `code_sql` the speaker stays silent until a station sends

- the own 5-tone ID (`selcall_id`, in the standard `selcall_std`), or
- the DTMF code `dtmf_code`, up to 8 digits. Other digits may come before it,
  none after it. An empty or invalid code never opens.

Then every signal is heard until there was none for `code_sql_hold` (10 s, 30 s,
1 or 5 min). The own PTT opens it as well, so the answer is heard. With
`code_sql_beep` the radio beeps when a code opens it.

It works in addition to the RF and tone squelch, it does not replace them. While
it is closed the green LED stays off and nothing goes to the recorder, but the
decoders go on. A tone search is always heard.

A code is no protection: anyone who hears it can send it.
