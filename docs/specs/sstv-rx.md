<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# SSTV Receive

## Behaviour
In SSTV mode the radio listens for a VIS header, detects the mode, then draws
the picture line by line on the screen, scaled to 160 × 128, re-timing each
line on its sync pulse. First Martin M1 (our TX mode) and Robot 36, then
Scottie S1 and PD 120 (the ISS). The last picture can be sent to the PC over
the host link.

## Interfaces
`protocols/SSTV/Decoder` (pure, host-testable): samples in, pixels out by
callback; `OpMode_SSTV` adds RX on `SOURCE_RTX` (mod: ADC; stock: I2S tap).
Picture buffer on the heap only while the mode runs (160 × 128 × 2 = 40 KB:
draw into the framebuffer instead, **budget decision**).

## Hardware facts
8 kHz FM audio is enough (RT3S `sstvRx.h:2-10`). Frequency discriminator
around 1900 Hz with 1500-2300 Hz pixel range (SSTV standard, not from the
reference).

## Edge cases
Slant from clock offset: line re-timing; noise burst: keep the line; mode
not supported: show its VIS code.

## Tests
Host: decode our own Martin M1 encoder's output (loopback), and a recorded
Robot 36 file. Radio: our TX into our RX.

## Isolation
`CONFIG_SSTV_RX`; `protocols/SSTV/` new files.
