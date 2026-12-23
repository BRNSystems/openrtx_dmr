<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# HR_C6000 FM Receive Copy

## Behaviour
An audio input driver that delivers the HR_C6000's own FM demodulator output
to the MCU: 8 kHz, 0-2.75 kHz flat, so the software demodulators of M17,
YSF, NXDN and P25 can receive on radios without the mod.

## Interfaces
- `audioDriver` for `SOURCE_RTX` at 8 kHz (a resampler to 24 kHz for the
  existing demodulators, or 8 kHz demodulator variants).
- Served at the chip's system interrupt (PC1); reads each 256-sample half
  over SPI.

## Hardware facts
RF `modem-hrc6000.md` 10.6 (doc): set-up and close values, page 2 0x030,
interrupt 0x82 bit 1, half detection by the last sample, 200 ms stall
restart, chip stays in FM for the session, restore 0x40 after a
transmission. The Plus 10 W receives every profile this way (RF
`hardware-mduv380.md` 3.1).

## Edge cases
Inverted I/Q by first LO side: the caller inverts (DB2OE `C6000_fmcopy.h`
comment); the SPI bus is shared with the DAC and DMR: take the HR_C6000
mutex per read, never in the interrupt.

## Tests
Host: half detection with recorded RAM snapshots. Radio: M17 and YSF from a
second radio; DMR still works after a session.

## Isolation
`CONFIG_HRC6000_FMCOPY`; `platform/drivers/audio/C6000_fmrx.cpp`.
