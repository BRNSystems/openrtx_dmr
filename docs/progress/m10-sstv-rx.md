<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M10 SSTV RX: Progress

Branch `m10-sstv-rx`, from `m7-stock-rx-tap` at `47a4b655`. Spec:
[../specs/sstv-rx.md](../specs/sstv-rx.md). Built and tested on the host;
nothing run on the radio.

## Done
- [x] docs: spec completed with the mode timings from Barber's Dayton 2000
  paper (sections and pages cited) and the full decoder design (`2bbe32f8`)
- [x] protocols: `protocols/SSTV/Modes` (`696e1880`), `Discriminator`
  (`f2fe1d5e`), `Decoder` (`b72a02a4`)
- [x] test: `tests/unit/sstv_rx.cpp`, `SSTV RX Test` (`969c9461`): pure
  tones; Martin M1 from `sstv.c` (plain, 0.1 % clock offset, noise at
  -6 dB, signal lost after a quarter); Scottie S1, Robot 36 and PD 120 from
  a test generator; unsupported VIS. Mean error < 4 (M1, S1), < 5 (R36,
  PD 120), < 10 in noise, on 0-255
- [x] rtx: row queue `rtx/sstv_rx` (`cb30ddd5`); RX in `OpMode_SSTV` with a
  decoder thread, `CONFIG_SSTV_RX` (`77297405`)
- [x] ui: picture on the main screen, unsupported VIS code (`c60d4ff8`)
- [x] target: `CONFIG_SSTV_RX` in MD-UV3x0 hwconfig.h (`64210d76`)
- [x] size report (below); every commit builds `openrtx_linux`,
  `openrtx_mduv3x0p`, `openrtx_mduv3x0p_mod`; `meson test` 38/38 OK

## In progress
Nothing. Next is the radio check list, which needs the user.

## Next step
On-radio checks below (each needs approval). Later step from the spec, not
started: send the last picture to the PC over the host link (needs a
picture buffer or a re-read of the framebuffer, see open question 3).

## Size (against `2bbe32f8`, the branch base)
| Image | flash | CCM (`.data`+`.bss`) |
|---|---|---|
| `openrtx_mduv3x0p` | 417 884 B (+4 904) | 29 112 B (+56) |
| `openrtx_mduv3x0p_mod` | 442 152 B (+4 900) | 34 736 B (+56) |

Heap while SSTV RX runs: about 7.3 KB (decoder 2.3 KB, discriminator
0.6 KB, audio blocks 1.9 KB, row queue 1.3 KB, thread stack 1 KB). The
`scripts/size_baseline.json` baseline predates M7, so its "change" column
also counts M7; the numbers above compare with a build of `2bbe32f8`.

## Decisions
- LO at 1700 Hz, not 1900 Hz: centre of 1100-2300 Hz.
- Robot 36 handled as a two-line frame; the separator frequency (line
  parity) is not used, the VIS timing and re-timing keep the parity.
- Picture drawn into the framebuffer, no 40 KB buffer.
- The decoder thread reads the input stream itself (as the codec2 encoder
  thread does), instead of the rtx thread copying blocks to it: no copy,
  and the rtx thread does nothing per block.
- The decoder gives 8-bit RGB rows; the queue keeps RGB565 (4 rows,
  1.3 KB instead of 1.9 KB).
- UI (answers the old open question 2): a picture takes over the main
  screen in SSTV mode, no redraw of the main screen meanwhile; the first
  key closes it. A picture that starts while a menu is open is not shown.
  PTT in "screen" source mode sends what is on the screen, so a received
  picture can be sent back.
- Decoder thread stack 1 KB, priority high (as the codec threads). Deepest
  path from `-fstack-usage`: `rxThreadFunc` 8 + `receive` 48 +
  `Decoder::sample` 8 + `decode` 24 + `closeScan` 8 + `emitLines` 32 +
  `sstvRx_pushRow` 24 + mutex lock, or `Discriminator::sample` 40 +
  `atan2f`: about 200 B before an exception frame (up to 104 B with FP).
  `_ui_drawModeInfo` stays at 504 B.

## Open questions
1. Decoder thread stack: confirm on the radio with `rtxctl.py stacks`
   ("sstv rx"); 1 KB has a wide margin on paper.
2. SSTV mode opens no speaker path: should RX audio also be heard while a
   picture decodes?
3. Host link transfer of the last picture (spec, later step): read the
   framebuffer back (lost when the screen changes) or keep a picture buffer
   (40 KB heap while the mode runs)?
4. Does the stock I2S tap deliver audio with the squelch closed? The
   decoder needs audio whatever the squelch does (radio check 4).

## Radio checks (none done; each needs approval)
1. Our SSTV TX (second radio) into this radio's RX, Martin M1: the picture
   appears row by row, colours right, no slant.
2. A Robot 36 / PD 120 picture from a PC (e.g. ISS recording) over the
   air.
3. `rtxctl.py stacks` and `memory` while a picture decodes ("sstv rx"
   stack, heap low water).
4. Both images: stock (I2S tap) and mod (ADC); with squelch open and
   closed.
5. A key press closes the picture and the main screen comes back; leaving
   SSTV mode during a picture does not crash; PTT during RX sends and RX
   resumes after TX.
6. An unsupported mode (e.g. Robot 24, VIS 4) shows "SSTV VIS 4: no mode".
