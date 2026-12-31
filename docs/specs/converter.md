<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Offset of an up or down converter

`CONFIG_CONVERTER`, `core/converter.h`, `ui_converter.c`. Off by default.

## Behaviour
With a converter between the antenna and the radio, the radio shows and speaks
the frequency at the antenna: the tuned one plus the offset. The radio itself is
tuned as ever, and only the tuned frequency is checked against the bands.

- Tools > More tools > Converter: use, offset in MHz (100 Hz steps, up to
  100 GHz either way), transmitting, and both frequencies of the channel.
- The main screen, the other side of dual watch and the scope put a C before a
  converted frequency. The voice says "Offset" before it. The large digits of the
  home screen are not used meanwhile: they have no room for the C and the
  thousands.
- A frequency typed in is one as shown. The keypad has three digits before the
  point; the thousands follow, because all bands of the radio are below 1000 MHz
  (489.55 for 10489.55). The automatic repeater shift does not apply.
- Only converters that keep the direction of the band: not those with the
  oscillator above the input, where frequencies run backwards.

## A setting, not a value of the channel
`converter_on`, `converter_offset` (100 Hz), `converter_tx`, at the end of
`settings_t`. `channel_t` is the record of the codeplug, stored in flash and
files with a fixed size and without 32 free bits. The converter also belongs to
the antenna line, not to a channel: with it in place all channels go through it,
and refusing to transmit has to hold on all of them.

## Transmitting
While the offset is used and `converter_tx` is off, `txDisable` of the rtx status
is set, from where every OpMode refuses; `state_txAllowed()`, the IP and game
links and scripts refuse early. PTT shows "Offset: no TX". Nothing clears another
inhibit. The UI thread watches the settings, so a change from the PC or a file
takes effect too.

## Which frequency where

| Place | Frequency |
|---|---|
| Main screen, dual watch, scope, voice | shown, with C or "Offset" |
| Channel editor, scan limits, scripts, recordings, codeplug files | tuned |
| Host link | tuned in all commands; STATUS ends with the offset |
| Event log | tuned; bit 31 of the frequency marks a converter |
| Web page | tuned, then the shown one in a line of its own |
| `rtxctl_rigctld.py` | shown |

The Doppler shift of the satellite tool is that of the tuned frequency, too small
behind a converter: leave Track shift off.

## Tests
`tests/unit/converter.cpp`; the STATUS and log formats in `test_rtxctl.py`. In the
emulator: typing, screens, refused PTT.
