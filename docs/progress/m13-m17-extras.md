<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M13: M17 Extras

Branch `m13-m17-extras`. Spec: [m17-extras.md](../specs/m17-extras.md).
Nothing flashed, nothing run on a radio.

## Done
- BERT pattern, frames, sync word, preamble; Viterbi erasures past the input.
- Destination book in `/m17/dest.txt`; settings Cmd Send, Cmd Length, Busy
  Wait; the rtx side (BERT, commands, busy wait).
- UI: M17 settings > Destinations (Unlink, Info, Echo, Save heard, then
  reflectors and stations; ENTER picks or sends, long `#` removes), BERT
  page (ENTER clears, `#` TX/RX), the three settings.
- Host link 0x68 (`core/hostlink_m17.c`), `rtxctl.py m17x`.
- Enabled on Linux and MD-UV3x0.

## Decisions (single-session finish, 2026-12-24)
- `rtxctl.py m17` already sends M17 text messages: the extras are `m17x`.
- Reflectors and stations are added on the PC (the file) or by Save heard;
  adding by hand on the radio is left for the codeplug-editing work.

## Radio checks
- ECHO and a link via a hotspot or reflector, PTT and Now.
- BERT between two radios or against a reference transmitter.
- A text message waits while the channel is busy, up to the setting.
