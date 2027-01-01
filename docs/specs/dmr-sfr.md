<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# DMR single frequency repeater: why it is not built

The idea: receive a call in one DMR timeslot and send it again in the other,
on the same frequency, while it is spoken. **Not built.** With what was measured
on this radio it cannot work with the present driver, and there is no sign that
another one could do it. Something that only looks like it on the
screen would disturb the channel, so it is left out.

## What it needs

ETSI TS 102 361-1: a timeslot is 30 ms, a burst in it 27.5
ms. Between two slots stay **2.5 ms**. A repeater on one frequency has to go
from receiving to sending and back in this gap, 33 times a second, and each
burst has to be on frequency from its first symbol.

## What the radio does

| Fact | Where from |
|---|---|
| One AT1846S, with one synthesizer, for receiving and sending. It is switched between the two | `radio_UV3x0.cpp` |
| After each change from RX to TX the carrier slid by **up to 1.2 kHz** during the burst. The inner symbols of DMR are at 648 Hz: too much for a receiver | measured with an SDR, commit 81644090 |
| 30 ms after the change it was still **250 Hz** off, with bit errors in the first burst. The driver waits two slots, 60 ms | the same; `TX_SETTLE_SLOTS` |
| Switched for M17, the carrier starts about **6 kHz** high and needs **50 ms** to settle, and 20 ms more after the PA comes on | measured with an SDR, [hardware-facts.md](../hardware-facts.md) |
| The PA needs about 2.5 ms to rise: the whole gap | the same; `dmr_UV3x0.cpp` |
| So the AT1846S stays in TX for all of a transmission, the other slot is silent, and the radio is deaf in it | `afterTimeslot()` |

60 ms of settling against a gap of 2.5 ms is a factor of 24. Keeping the
AT1846S in TX does not help, as it then receives nothing.

The timing of the HR_C6000 is a second problem, open and not measured: it
follows the received signal with the one setting of register 0x40 and makes its
own timing with the other. Whether it can send a burst in the timing of a
received one without a loss of sync is not known. It does not matter while the
carrier is the limit.

## What would change this

An SDR recording in which the carrier is within 100 Hz less than 2.5 ms after
the change from RX to TX. That takes a way to keep the synthesizer locked that
neither the register list we have nor the driver shows. Without it there is
nothing to build on.

## Instead

- The [parrot repeater](parrot.md) records an over and sends it after its end, on one
  frequency, with a time limit and a share of the hour. It works in DMR too.
- A DMR repeater on two frequencies needs a second radio.
