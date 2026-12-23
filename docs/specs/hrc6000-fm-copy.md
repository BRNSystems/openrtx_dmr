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

## Design (implementation session, 2026-12-23)
- Selection: on a stock build with the flag, the `SOURCE_RTX` device is a
  router in `C6000_fmrx.cpp`: an 8 kHz stream goes to the FM copy, any
  other rate to the ADC driver as today. Mod builds are unchanged. 8 kHz
  only: resampling, or 8 kHz demodulators, is M9's choice.
- Stream: circular double or linear, its size a multiple of 512 samples,
  so each 256-sample chip half lands inside one stream half.
- Events: the audio thread (1 ms) reads the system interrupt line PC1. It
  stays low while any flag of 0x82 is set (our `dmr_UV3x0.cpp`,
  `handleEvents()`), so polling its level misses nothing. Low: read 0x82;
  with bit 1, read the new half, then clear bit 1 in 0x83.
- Half detection, as read here from "by the last sample": at each event
  read the last sample of both halves; the half whose last sample changed
  since the previous event is the new one. Neither or both changed:
  alternate from the previous one. To check against RF 10.6.
- Layout: half 0 at page 2 0x030, half 1 right after it (0x230), read with
  one 16-bit-address burst per half. Contiguity and the burst read with
  16-bit addresses are assumptions (open).
- Samples are swapped from big endian in place in the stream buffer; no
  extra buffer on the 512-byte audio thread stack.
- Stall: no event for 200 ms restarts the copy (stop, start).
- Chip calls: `HR_C6000::startFmCopy()` / `stopFmCopy()`; until the 10.6
  values are documented here `startFmCopy()` returns -ENOTSUP.

## Open
See `docs/progress/m8-hrc6000.md`: set-up and close values, the value of
0x40 to restore after a transmission, contiguity of the halves, 16-bit
burst read, I/Q inversion per band.
