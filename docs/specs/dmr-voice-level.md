<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Level of DMR voices

Setting `dmr_voice_level` (DMR Extras > Voice level, default As sent), DMR and
DMR2, receiving only:

- As sent: the decoder's samples, untouched.
- Auto: the gain of a frame (20 ms) aims at a peak of 12000, between -6 and
  +18 dB. It falls within the frame that is too loud and rises by 7 dB a
  second; it stays in pauses (peak below 400). Each call starts at 0 dB.
- -6 dB, +6 dB, +12 dB: fixed; what does not fit is clipped.

The gain changes linearly within a frame. The recorder keeps the frames as
received, and the PC gets the audio as decoded.

`core/voice_level.h`, applied by `core/dmr_codec.c`; 2 bytes, on the stack of
the decoder thread. Tests: `tests/unit/voice_level.cpp`. By ear: open.
