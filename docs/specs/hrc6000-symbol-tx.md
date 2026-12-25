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
Underrun: idle symbols and count the event; no timeslot interrupt for
200 ms by default: stop; txDisable: stop at the next interrupt; leaving the
mode restores our FM receive set-up (see `docs/hardware-facts.md` 4a).

## Tests
Host: half selection and slot counting with a fake interrupt sequence.
Radio: M17 test pattern into an SDR, deviation and symbol rate measured
(DB2OE measured 4799.97 Bd, README).

## Isolation
`CONFIG_HRC6000_SYMBOLS`; `platform/drivers/audio/C6000_symtx.cpp` (own
name and design); commits: drivers HR_C6000 register methods, audio driver,
docs.

## Design (implementation session, 2026-12-23)
Written without the RF document at hand: what it still has to supply is
under Open.
- Selection: on a stock build with the flag, the `SINK_RTX` device is a
  small router in `C6000_symtx.cpp`. A 4800 symbols/s stream goes to the
  chip; 2400 is reserved but rejected until rate doubling is implemented.
  Other rates go to the PWM driver, so tone modes keep their path.
- Stream: circular double buffer, each half a whole number of slots (144
  symbols at 4800/s). Both halves count as filled at start; a half the
  producer did not refill since it was last sent is an underrun.
- Slots: the n-th timeslot interrupt of the session writes the half the
  slot after it reads, alternating from half 0 (RF 10.3: slot n + 1 reads
  0x00 when n is odd). Interrupt 1 writes idle symbols, data from
  interrupt 2, on air from slot 3; the PA may be keyed from interrupt 2.
  After the last data half: two idle halves, and the session ends at the
  third interrupt, so one idle slot goes on air after the last symbol.
- Packing: 4 symbols per byte, the first in bits 7:6 (RF 10.3), dibits as
  ETSI TS 102 361-1 table 10.3 (+3 = 01, +1 = 00, −1 = 10, −3 = 11). The
  mapping is assumed for page 2, not documented: verify on radio.
- Idle: a symbol 0 packs as +1 and −1 alternating (zero mean, the smallest
  deviation). The idle pattern is the profile's (RF 10.3): a software
  choice.
- Deviation: `scaleModulation()` scales each calibrated value by target /
  1944 Hz, clipped to 255, and reports the clip.
- Timeslot events: the audio thread (1 ms) polls the EXTI line 0 pending
  bit, with the line unmasked in EXTI_IMR and the EXTI0 interrupt left
  disabled in the NVIC (RM0090, chapter "Interrupts and events", EXTI
  functional description: an unmasked line sets its pending bit on the
  selected edge; to verify on radio). No change to `dmr_UV3x0.cpp`; start is
  refused (-EBUSY) while line 0 is already unmasked, i.e. DMR runs.
- PA: the driver does not drive PA pins. It calls the function the radio
  driver set with `C6000symtx_setPaControl()` at interrupt 2 and at the end
  (M9; M8 had `C6000symtx_paAllowed()` to poll).
- Stop: the sync after a stop waits for the end of the session, so it
  returns after the last symbol and the idle slot (M9).
- Chip calls: `HR_C6000::startSymbolTx(idle)` / `stopSymbolTx()` hold the
  set-up and close sequences of `docs/hardware-facts.md` 4a; idle goes into
  both halves before the chip's own timing starts. `writeSymbols()` writes
  a half and arms the next slot (0x41 = 0x80). Close returns to our FM
  receive set-up, not RF's DMR one: the session runs inside an FM-type
  OpMode.
- 2400 symbols/s: a 4800/s stream with each symbol twice (RF 10.1); still
  refused until M9 needs it.

## Open
See `docs/progress/m8-hrc6000.md`: the dibit mapping of page 2, and the
radio checks.
