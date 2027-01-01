<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Audio rate

Targets whose speaker is the HR_C6000 DAC (MD-UV3x0, DM-1701, CS7000,
CS7000 Plus) play 8 kHz whatever the stream asks: they set
`CONFIG_SPEAKER_RATE_MAX` to 8000, offer `audio_rate` 8 kHz only (also over
a 16 kHz value saved before, `audioRate_hzOf()`), and hide it from the
Recorder menu, so their files match what they play (user, 2026-12-26).

Setting `audio_rate` (`[recorder]`): 8 kHz (default) or 16 kHz, for the WAV
recordings and the USB sound card's recording stream.

## Loop rate

`core/audio_loop` takes the loop rate as a parameter, 8000 or 16000 Hz.
A block is always 20 ms: 160 or 320 samples. The input stream keeps its
rate where it can: with `CONFIG_MIC_OVERSAMPLE` 8 it is 64 kHz for both
(decimation 8 or 4); with 6, 48 kHz (6 or 3); with 1, the loop rate. The
output stays 48 kHz, raised by straight lines by 6 or 3 (`core/audio_rate`).
The buffers are the same size at both rates; the loop and its decimator are
allocated when it starts.

Decimation: 8 kHz is the average of the samples, as before. 16 kHz is two
averages one after the other, a triangle of up to 7 taps through
`core/fir.hpp`; the plain average of 4 lets 32 % of a 12 kHz tone fold back,
the triangle 10 %. Limits in `tests/unit/audio_rate.cpp`.

## Users

| User | Rate |
|---|---|
| WAV recording (FM RX, mic memo) | `audio_rate` |
| USB sound card, recording stream | `audio_rate`; on USB the same rate, or with `usb_sound_48k` 48 kHz, each sample repeated 6 or 3 times by straight lines; ring, target and slack twice as large at 16 kHz |
| WAV playback | the rate of the file's `fmt` chunk, 8 or 16 kHz; the stream runs at that rate, or at `CONFIG_SPEAKER_RATE_MAX` with each block decimated (low-pass) when the speaker is slower |
| WAV file of another rate | refused: `-EPROTONOSUPPORT`, "Only 8/16 kHz" on the Recorder screen |
| Codec2, AMBE+2 | 8 kHz |
| FM TX (mic through the MCU, recording sent, PC audio) | 8 kHz, always |
| PC to radio ring | 8 kHz; the average of 6 when the card runs at 48 kHz |

A 16 kHz WAV sent over FM is decimated by 2 (triangle) so the air audio stays
band-limited.

## Files

The recorder frame is 160 samples at either rate (10 ms at 16 kHz, 320 B
PCM, 160 B mu-law), so frame sizes, the queue and the file code are
unchanged; the status counts 20 ms units. `struct recHeader.rate` holds the
rate; `struct recCall.rate` goes through the queue (start record 24 bytes) and
a change of rate starts a new file. The WAV `fmt` chunk carries 8000 or 16000
and the matching byte rate. Files made by a PC at 8 or 16 kHz play. The
recorder queue grows from 2048 to 4096 bytes (16 kHz PCM is 32 KB/s).

## To measure on the radio

- ADC and DMA at 64 kHz unchanged: CPU of the audio thread at 16 kHz (FIR on
  every input sample) against 8 kHz.
- Queue drops (`dropped`) recording 16 kHz PCM during flash commits.
- WAV playback of a 16 kHz file: gaps; PWM output band.
