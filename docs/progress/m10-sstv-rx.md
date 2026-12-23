<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M10 SSTV RX: Progress

Branch `m10-sstv-rx`, from `m7-stock-rx-tap` at `47a4b655`. Spec:
[../specs/sstv-rx.md](../specs/sstv-rx.md). Nothing built or run yet.

## State
- [x] docs: spec completed with the mode timings from Barber's Dayton 2000
  paper (sections and pages cited) and the full decoder design
- [ ] protocols: `protocols/SSTV/Modes`, `Discriminator`, `Decoder`
- [ ] test: `tests/unit/sstv_rx.cpp` (M1 loopback with `sstv.c`, slant,
  noise; other modes from a test generator), registered in meson.build
- [ ] rtx: RX in `OpMode_SSTV` with a decoder thread, `CONFIG_SSTV_RX`
- [ ] ui: draw rows into the framebuffer; show unsupported VIS code
- [ ] target: `CONFIG_SSTV_RX` in MD-UV3x0 hwconfig.h
- [ ] size report, radio check list

## Next step
Write `openrtx/include/protocols/SSTV/Modes.hpp` + `.cpp` (table of the
spec), `Discriminator.hpp/.cpp` (taps: generate with a windowed-sinc script
in the scratchpad, paste as `static constexpr`), `Decoder.hpp/.cpp`, then
the test.

## Decisions
- LO at 1700 Hz, not 1900 Hz: centre of 1100-2300 Hz.
- Robot 36 handled as a two-line frame; the separator frequency (line
  parity) is not used, the VIS timing and re-timing keep the parity.
- Picture drawn into the framebuffer, no 40 KB buffer.

## Open questions
1. Decoder thread stack size: to measure (`rtxctl.py stacks`).
2. How the UI keeps the drawn picture when it redraws the screen.

## Radio checks (none done; each needs approval)
1. Our SSTV TX (second radio) into this radio's RX, Martin M1.
2. A Robot 36 / PD 120 picture from a PC (e.g. ISS recording) over the air.
3. `rtxctl.py stacks` and `memory` while a picture decodes.
