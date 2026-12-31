<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Frequency trim

`CONFIG_FREQ_TRIM`, MD-UV3x0 only. For a radio whose reference oscillator is off.

Setting `freq_trim`, Settings > Radio > TX & shift > Frequency trim: -10.0 to +10.0
ppm in steps of 0.1, 0 by default. Above 0 raises a radio that measures low. It
applies to every frequency the radio is tuned to, in reception, transmission and
the band scope. 0.1 ppm is 43 Hz at 433 MHz; the AT1846S tunes in steps of 62.5 Hz.

The correction is made in the frequency given to the AT1846S
(`setTrimmedFrequency()` in `radio_UV3x0.cpp`, `core/freq_trim.h`). The bias of
the oscillator itself (factory calibration, HR_C6000 registers 0x47, 0x48 and
0x04) stays: its step in Hz is not documented, and it is part of the modulator.

`dmr_tx_shift` and `pocsag_tx_shift` come on top, for transmission in those modes.
Set the trim first, in FM.

How to set it: transmit a carrier in FM into a dummy load at the lowest power,
measure it with a counter or a receiver of known accuracy, and enter
(wanted - measured) / wanted in ppm.

**Verify on radio**: a trim of +2.0 ppm moves the FM carrier at 433.5 MHz up by
about 870 Hz.
