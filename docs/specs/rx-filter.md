<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Equalizer and tone notch for received audio

`CONFIG_RX_FILTER`, and `CONFIG_FM_RX_FILTER` for FM voice. Off by default.

## Which audio passes through the MCU
On the MD-UV3x0, from the code:

| Received | Way to the speaker | Filters |
|---|---|---|
| FM voice, filters off | AT1846S, HR_C6000, amplifier: `SOURCE_RTX` to `SINK_SPK` only sets chip register 0x26 | no |
| FM voice, filters on, stock build | HR_C6000 I2S tap, MCU, HR_C6000 DAC | yes |
| FM voice, filters on, `_mod` build | discriminator, ADC, MCU, HR_C6000 DAC | yes, after a low cut and a de-emphasis |
| DMR, M17, System Fusion voice | decoded by the MCU, HR_C6000 DAC | yes |
| Data modes, SSTV heard, the scope | in the chips; the MCU has a copy for the decoders | no, and the copy stays as it is |
| Prompts, beeps, playback | made by the MCU | no |

The FM copy (`hrc6000-fm-copy.md`) is baseband for soft demodulators: it is not
heard, and a filter would spoil it. The filter follows the voice decoder instead.

## FM through the MCU
`core/fm_rx_filter.h`. When the squelch opens and a filter is on, the FM OpMode
opens `SOURCE_RTX` to `SINK_MCU` and `SOURCE_MCU` to `SINK_SPK` with a duplex loop of
`core/audio_loop` at 8 kHz, in place of the direct path. The loop filters a block
of 20 ms and plays it: about 40 ms later than the direct path.

- The loop has one user. This one gives way to the recorder and the USB sound
  card; the direct path takes over until the next time the squelch opens. It has
  precedence over the caller ID, whose decoders hear the loop's input anyway.
- If the loop does not start, ends, or gets nothing but zeros for 200 ms, the
  direct path takes over: never silence because of a filter.
- Turning a filter on or off acts at once, also while something is heard.
- Before TX, and when the mode ends, the loop is stopped.

## Filters
`core/RxFilter.hpp`, 8 kHz, single precision, on the second order case of
`core/iir.hpp`. Coefficients: Robert Bristow-Johnson, "Audio EQ Cookbook", W3C
Working Group Note, https://www.w3.org/TR/audio-eq-cookbook/

- Discriminator only (`CONFIG_FM_RX_FLAT`), what the chip does for voice: high
  pass at 300 Hz, above the CTCSS tones, and two poles at 300 Hz with a zero at
  0 Hz, which fall by nearly 6 dB an octave; together 1 at 1000 Hz, -18 dB at
  100 Hz, -7 dB at 3000 Hz.
- Bass: low shelf at 400 Hz. Mid: peak at 1000 Hz, Q 0.7. Treble: high shelf at
  2200 Hz. Each -4 to 4 steps of 3 dB. A band at 0 costs nothing. FM audio
  has 300 to 3000 Hz (`hardware-facts.md` section 3), hence the corners.
- Notch: -3 dB width 100 Hz at every frequency, alpha = tan(pi 100 / 8000)
  instead of the one from Q. By hand, 300 to 3000 Hz in steps of 10
  Hz (at least 15 dB between two steps), or automatic.
- After them the gain drops at once for a sample beyond full scale and comes
  back in about 100 ms, so a boost never wraps or clips.

## Automatic notch
`core/ToneFinder.hpp`: `Goertzel` on 55 frequencies from 300 to 3000 Hz, blocks of
160 samples (50 Hz apart). Over one second it keeps the mean and the smallest
power of each. A steady tone is a frequency whose smallest power is well above
the mean of the others: speech and noise have gaps at every frequency. Its exact
place comes from the two strongest neighbours. The notch follows every second and
is lifted after two seconds without a tone. Alone, a tone is met within 2 Hz and
lowered by more than 25 dB; under speech four times as loud within 8 Hz, by more
than 15 dB. The finder looks at the audio before
the notch.

## Settings
At the end of `settings_t`: `rx_bass`, `rx_mid`, `rx_treble`, `rx_notch`,
`rx_notch_hz`.

## Cost
All state on the heap while audio is heard. Multiply-adds per sample: 5 for each
filter in use, 110 for the finder. Estimated at 168 MHz, not measured: about 0.5 %
for each filter, 4 % for the finder.

## Tests
`tests/unit/rx_filter.cpp`: response at some frequencies, full scale with every
band up, depth of the notch, a tone found under speech-like sound, none found in
noise or speech. `tests/unit/fm_rx_filter.cpp`: starting, stopping and the
fallbacks.

## Open (radio)
On an MD-UV390 Plus, 2026-12-31: the loop runs in FM (9 KB of heap) and is freed. A
USB sound recording cannot show what it does, as USB sound takes the loop. Nobody
has listened yet, so these are open:
Does the tap deliver with the chip's own speaker path off (register 0x26 =
0xFE)? Does it contain what the DAC plays (an echo)? On a `_mod` build, does the
discriminator (gain 32, as recordings) clip on a wide signal? The loudness against the
direct path, and the processor load.
