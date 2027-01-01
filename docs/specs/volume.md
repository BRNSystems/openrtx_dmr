<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Finer Volume

Plan item 11c, batch N. The knob is read in 256 steps, the speaker gets 62
levels. Where they go, on the MD-UV380 family:

| Step | Values | Loss |
|---|---|---|
| Knob ADC, 12 bits, about 0.8 mV a step over 20 to 1650 mV | about 2000 | none |
| `platform_getVolumeLevel()` | 256 | none that matters: each is some 8 ADC steps |
| `state_volume()`, mean with the value before | 256 | none |
| `audio_MDx.cpp`, volume / 4 - 32 | 62 and off | **here** |
| HR_C6000 register 0x37, DAC gain, steps of 1.5 dB | 62 and off | the register has no more |

So the gain register is the limit. Its 62 steps also cover 91.5 dB, of which
the lower half can hardly be heard: most of what one hears is in a part of the
turn.

## Behaviour

Settings > Accessibility. As delivered everything is as before.

- **Volume steps** (`volume_fine`): 1.5 dB, or 0.5 dB.
- **Volume range** (`volume_range`): 91 dB as before, 60, 45 or 30 dB. The
  loudest stays, the quietest is that much below it, and the turn between them
  is spread evenly. Fully down is always off. This alone makes the knob finer
  to the hand: 45 dB has half the change for the same turn.
- **Volume low half** (`volume_low`): As before, or Reversed. See below.

| Range | Levels at 1.5 dB | Levels at 0.5 dB |
|---|---|---|
| 91 dB | 62 | 181 |
| 60 dB | 41 | 121 |
| 45 dB | 31 | 91 |
| 30 dB | 21 | 61 |

## Steps of 0.5 dB

The codec has a second gain behind the DAC: the line output, register 0xE4
bits 7:6, in steps of 2 dB. With 0, 2 or 4 dB there, and the DAC in its steps of
1.5 dB, each half dB can be made: 2 dB - 1.5 dB = 0.5 dB, 4 dB - 3 dB = 1 dB.
The line output is never above 4 dB and the sum never above the loudest of
before.

Register 0xE4 also holds the two stages of the microphone gain, which the rtx
thread writes. Both writers go through `HR_Cx000::setCodecGain()`, which
keeps the bits of the other one, under a mutex.

The gain changes only when the knob moved by two of its 256 steps, so that its
noise does not write to the chip all the time.

## The low half

The driver writes gains below 0 as the lowest five bits of the number with bit 6
clear. That is right if the register counts up from the quietest (bit 6 is then
the upper half). If bit 6 is a sign and the rest the amount, the low half of the
knob is the wrong way round: loud near off, quietest at the middle. The data
sheet at hand does not describe the register, so it has to be heard; **Reversed**
writes the amount. A gain of 0 dB was written as the bottom of the low half, a
hole in the middle of the knob under the first reading; it now has bit 6 set,
which is 0 dB under both.

## Interfaces

`core/volume.h`: `volume_gain()` gives DAC and line gain for a volume,
`volume_moved()` whether to apply a new one. `CONFIG_VOLUME_GAIN`, MD-UV3x0 and
the emulator, which has the settings but no such chip.

## Tests

Catch2: as delivered each of the 256 volumes gives the gain of before; louder
volumes are never quieter; steps are 0.5 dB with the fine setting; ends.

## Open

- That the line output steps are 2 dB comes from a comment in
  `HR_C6000_GDx.cpp` (01 = 2 dB); that 10 is 4 dB is assumed. If either is
  wrong the volume goes up and down by turns with **0.5 dB**: then it must go
  back to 1.5 dB. That is why 1.5 dB is the default.
- Which way round the low half is.
