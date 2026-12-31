<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Microphone compressor

A quiet voice is raised and a loud one lowered before it is transmitted, so
that both are heard well. Off by default.

`mic_comp` (Settings > Radio > TX & shift > Mic compressor): Off, Light,
Medium, Strong. A quiet voice is raised by at most 6, 12 or 18 dB.

## Where it works

Where the voice goes through the MCU: FM, M17, DMR and Fusion. For FM the
setting sends the over through the MCU, as `rec_fm_tx` does. Not the audio of
the PC, recordings, tones or a memo of the recorder: only the microphone while
transmitting. A recording of an own FM over holds the voice as spoken; the
level shown while transmitting is that of the microphone.

DMR and Fusion need the vocoder of the MCU. A radio where the chip does the
voice has no setting.

## How

`core/mic_comp.c`, on samples at 8 kHz after the DC filter, in steps of 2 ms:

- The level is the peak: up at once, down with a time constant of 128 ms.
- Two to one: a voice 12 dB quieter comes out 6 dB quieter. A peak of 12000 of
  32767 keeps its level, louder ones are lowered.
- **Pauses.** Below a peak of 150 the gain is 1, up to 500 it rises to what the
  curve says. So background noise is not raised between words: after a word
  the gain is back at 1 within 0.4 s. On an MD-UV390 Plus the mean of silence
  is 5 to 20 and that of speech 170 to 500 ([mic-vox.md](mic-vox.md)).
- The gain moves in a straight line within each step, and a sample that does
  not fit is limited.

Integers only: one division and one square root (16 rounds) every 2 ms, a
multiplication and a division a sample.

## Tests

`tests/unit/mic_comp.cpp`: the curve, the three strengths, silence after
speech is bit for bit what came in, no overflow. **On the radio** the numbers
150, 500 and 12000 need an ear: noise of a car, and the external microphone.
