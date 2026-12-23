<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# HR_C6000 Symbol Transmit

## Behaviour
An audio output driver that sends 4FSK symbols through the HR_C6000's
physical layer mode: the stream carries one symbol per sample (−3, −1, +1,
+3; 0 = idle) at 4800 symbols/s, and the chip shapes and modulates them. M17,
YSF and NXDN transmit through it on stock radios, without the PWM path.

## Interfaces
- `audioDriver` for `SINK_RTX` when the OpMode asks for symbols; circular
  double buffer only.
- Served from the existing HR_C6000 audio thread at each timeslot
  interrupt (PC0); a stop returns after the last symbol and one idle slot.
- Deviation target in Hz per mode (M17 2400 outer, C4FM 1800 / 0.946).

## Hardware facts
All from RF `modem-hrc6000.md` 10.3 (doc) — set-up and close sequences, TX
RAM halves, which half to write at which interrupt, PA keying at the second
interrupt, idle at the end, Mod1/Mod2 scaling from the calibrated pair. A
radio with a stored DMR calibration ≥ 204 gets too little deviation (DB2OE
README "Known limitations").

## Edge cases
Underrun: idle symbols, one warning; no timeslot interrupt for 200 ms:
stop; txDisable: stop at the next interrupt; leaving the mode restores the
DMR receive set-up (RF 10.4 rule 4).

## Tests
Host: half selection and slot counting with a fake interrupt sequence.
Radio: M17 test pattern into an SDR, deviation and symbol rate measured
(DB2OE measured 4799.97 Bd, README).

## Isolation
`CONFIG_HRC6000_SYMBOLS`; `platform/drivers/audio/C6000_symtx.cpp` (own
name and design); commits: drivers HR_C6000 register methods, audio driver,
docs.
