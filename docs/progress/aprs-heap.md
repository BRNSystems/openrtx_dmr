<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Data mode state on the heap: Progress

Branch `aprs-heap`, from `mduv3x0p-features` at `ead6c73c`. Answers open
question 4 of [m7-stock-rx-tap.md](m7-stock-rx-tap.md). Built, host tested,
**not run on a radio**.

## Done
- [x] rtx: APRS: `struct ax25_afsk_decoder` (10 896 B) allocated in
  `enable()`, freed in `disable()`; on failure the mode transmits only
- [x] rtx: YSF: modulator, demodulator, frame encoder and decoder
  (2 776 B) in a `SignalChain` allocated in `enable()`, freed in
  `disable()`; on failure the mode stays off (`update()` does nothing)
- [x] test: `OpMode heap Test` (`tests/unit/opmode_heap.cpp`): the
  decoder is not inside `OpMode_APRS`, three enable/disable cycles
  allocate it and give back every byte (mallinfo2, or the sanitizer's
  counter under ASan). Builds the tree with APRS, RTTY and POCSAG RX on,
  since Linux has no data modes
- [x] rtx: APRS: `<cstdio>` include, needed for `sniprintf` on Linux

## Size (`scripts/size_report.py --compare`, against `ead6c73c`)
| Image | flash | smallram (CCM) |
|---|---|---|
| `openrtx_mduv3x0p` (stock) | +12 B | 31 448 → 20 560 (-10 888 B) |
| `openrtx_mduv3x0` (stock) | +12 B | 31 448 → 20 560 (-10 888 B) |
| `openrtx_mduv3x0p_mod` | +92 B | 37 104 → 23 440 (-13 664 B) |

Stock is now 31.4% of the CCM, against the 16 448 B of
`size_baseline.json` (+4 112 B: tap and features since the baseline).
The baseline was not updated. Heap cost while the mode runs: 10 896 B for
APRS, 2 776 B for YSF, both from the 89.6 KB heap in main RAM.

## Decisions
- APRS decoder for the whole mode session, not per RX start: TX and RX
  alternate within one session and the task asked enable/disable.
- `OpMode::enable()` stays `void`: a failed allocation leaves the mode
  inert rather than changing the interface of every mode.
- Not moved: `m17Mode` (1 928 B, mod only): its size is the upstream
  `M17::FrameDecoder` (Viterbi 1 048 B) and `Demodulator`; keeping the
  upstream OpMode layout. `rttyMode` 240 B, `pocsagMode` 256 B: too small
  to be worth it. SSTV already allocates on start. I2S tap `upsample`
  (296 B) is driver state, left.
- No Linux test for YSF: `OpMode_YSF.cpp` is not in the Linux sources
  (needs the DMR codec).

## Radio checks (none done; each needs the user's approval to flash)
1. APRS on stock and mod: receive a message, send one, receive again;
   `rtxctl.py memory` before, during and after the mode shows the heap
   back to where it was.
2. YSF on the mod: call TX and RX, switch modes in and out a few times.
