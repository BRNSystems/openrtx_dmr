<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# audio-formats

Spec: `docs/specs/audio-formats.md`.

## Done
- `core/ima_adpcm`: IMA ADPCM mono blocks (84 bytes, 161 samples) as an
  encoder and a decoder stream; tests in `tests/unit/ima_adpcm.cpp`.
- `rec_file`: format 5, WAV tag 0x11 with `fact` chunk; other block sizes
  refused. Tests in `tests/unit/rec_file.cpp`.
- Setting `rec_wav_format` (16-bit, ADPCM, mu-law), in the last settings
  byte's reserved bits; the legacy WAV mu-law choice is retained.
- Recorder: capture, own FM TX, playback and FM send of ADPCM.
- Partial blocks are padded at an ordered session boundary and their valid
  sample count travels through the queue and WAV `fact` into playback.
- The original branch reports checks with ffmpeg and sox (decoded tone at
  30 dB SNR, in time) and in the emulator (8 and 16 kHz memo recorded,
  played to the end); these need repeating on the integrated build.

## Radio checks
- Memo and FM over in each WAV format at 8 and 16 kHz; play on the radio
  and on a PC.
- Time shown during ADPCM playback against a stopwatch.
- `dropped` while recording ADPCM during flash commits.
- Send an ADPCM WAV in FM (TX: needs approval).
