<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# WAV recording formats

Setting `rec_wav_format` (`[recorder]`, Settings > Recorder > WAV format):
how a WAV recording stores its samples, independent of `audio_rate`.

| Choice | WAV format tag | Bits/sample | Size against PCM |
|---|---|---|---|
| 16-bit (default) | 1, PCM | 16 | 1 |
| ADPCM | 0x11, IMA ADPCM | 4 (+ 4 bytes a block) | 0.26 |
| mu-law | 7, G.711 mu-law | 8 | 0.5 |

`rec_fm_format` and `rec_memo_format` choose Codec2, AMBE+2 or WAV; WAV
takes the `rec_wav_format` encoding. The old fourth choice "WAV ulaw"
remains available and preserves existing saved settings. Own FM overs
recorded while the FM format is a codec use
`rec_wav_format` (they were always mu-law). Playback reads all three,
whatever the setting. The USB sound card is not affected: it stays 16-bit
PCM at 48 kHz.

16 MB holds about 66 min of 8 kHz ADPCM, 33 min at 16 kHz.

## IMA ADPCM

Source: IMA Digital Audio Focus and Technical Working Groups, "Recommended
Practices for Enhancing Digital Audio Compatibility in Multimedia Systems",
revision 3.00, 1992 (the 89-step table and the index changes), and the
Microsoft "Multimedia Standards Update" of 1994 for the WAV layout of format
0x11. Module `core/ima_adpcm`, no file system.

- Mono block, little-endian: the first sample as int16, the step index
  (0 - 88), a zero byte, then 4-bit codes of the following samples, the
  earlier sample in the low nibble.
- Block of 84 bytes: 1 + 160 = 161 samples (`nBlockAlign` 84,
  `wSamplesPerBlock` 161, `wBitsPerSample` 4, `cbSize` 2). A mono block
  always holds an odd number of samples, so a block cannot match the 160
  samples of a recorder frame: the encoder and the decoder are streams that
  carry a partial block between frames. The step index carries from block to
  block; the predictor restarts from the exact sample in each header.
- The recorder frame of ADPCM is one block (84 bytes): the queue and the
  file code stay frame-based. The encoder emits 160 blocks for every 161
  frames of 160 samples; samples of a block not completed when a recording
  ends (under 20 ms) are dropped.
- `fmt ` chunk of 20 bytes, then a `fact` chunk with the sample count
  (blocks x 161), patched with the RIFF and data sizes.
- Playback and FM send decode block by block into 160-sample frames. Only
  84-byte blocks are played: an IMA file of another block size is refused
  with `-EPROTONOSUPPORT` (ffmpeg 4.4 and later: `-c:a adpcm_ima_wav -block_size 84`).
- Encoder and decoder share the same update of predictor and index, so the
  decoder reproduces the encoder's predictor exactly.

## Memory

Each stream state is 90 bytes: one block plus the predictor, index and
position. One sits in the recorder (own FM TX), one in each of playback and
send (all on the recorder's heap allocation), one is allocated by
`rec_capture` while an ADPCM capture runs. The recorder also holds 640 bytes
of send scratch on its heap to keep the audio loop's stack small. Nothing
is added to .bss.

## To check on the radio

- Record a memo and an FM over in each WAV format at 8 and 16 kHz; play on
  the radio and on a PC (`ffprobe`, `aplay`, Audacity).
- Time shown while playing an ADPCM file against a stopwatch.
- Queue drops (`dropped`) while recording ADPCM during flash commits.
