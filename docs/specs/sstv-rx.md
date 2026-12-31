<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# SSTV Receive

## Behaviour
In SSTV mode the radio listens for a VIS header, detects the mode, then draws
the picture line by line on the screen, scaled to 160 × 128, re-timing each
line on its sync pulse. First Martin M1 and Robot 36, then
Scottie S1 and PD 120 (the ISS). The last picture can be sent to the PC over
the host link (later step, not in the first commits).

## Source of the mode timings
All timings below come from one public document:
JL Barber (N7CXI), *Proposal for SSTV Mode Specifications*, presented at the
Dayton SSTV forum, 20 May 2000 (copy:
<https://www.darc.de/fileadmin/filemounts/distrikte/q/ortsverbaende/01/images/SSTV/Dayton_Paper.pdf>).
The pages carry no printed number; "p." is the PDF page.

- VIS header: section "VIS Code and Robot calibration header", p. 2.
  300 ms 1900 Hz leader, 10 ms 1200 Hz break, 300 ms 1900 Hz leader, 30 ms
  1200 Hz start bit, 7 bits LSB first of 30 ms (1100 Hz = 1, 1300 Hz = 0),
  30 ms even parity bit (even = 1300 Hz, odd = 1100 Hz), 30 ms 1200 Hz stop
  bit. "All mode specifications begin immediately after the VIS stop bit."
- Scottie S1 (VIS 60), S2 (56): section "SCOTTIE MODES", p. 3. RGB, scan
  order G, B, R, 256 lines. Scan 138.240 ms (S1), 88.064 ms (S2). First line
  only: 9.0 ms 1200 Hz "starting" sync. Then each line: 1.5 ms 1500 Hz
  separator, green, 1.5 ms 1500 Hz separator, blue, 9.0 ms 1200 Hz sync,
  1.5 ms 1500 Hz porch, red.
- Martin M1 (VIS 44), M2 (40): section "MARTIN MODES", p. 4. RGB, G, B, R,
  256 lines. Scan 146.432 ms (M1), 73.216 ms (M2). Line: 4.862 ms 1200 Hz
  sync, 0.572 ms 1500 Hz porch, green, 0.572 ms separator, blue, 0.572 ms,
  red, 0.572 ms (all separators 1500 Hz).
- Robot 36 (VIS 8): section "ROBOT 36 COLOR", p. 5. 240 lines. Each line:
  9.0 ms 1200 Hz sync, 3.0 ms 1500 Hz porch, 88.0 ms Y, 4.5 ms separator
  (1500 Hz on even lines, 2300 Hz on odd), 1.5 ms 1900 Hz porch, 44 ms
  chroma: R-Y on even lines, B-Y on odd lines, each averaged over two lines.
- Robot 72 (VIS 12): section "ROBOT 72 COLOR", p. 6. 240 lines. 9.0 sync,
  3.0 porch, 138 ms Y, 4.5 ms 1500 Hz separator, 1.5 ms 1900 Hz porch, 69 ms
  R-Y, 4.5 ms 2300 Hz separator, 1.5 ms 1500 Hz porch, 69 ms B-Y.
- Wraase SC2-180 (VIS 55): section "WRASSE SC2-180", p. 7. 256 lines.
  5.5225 ms sync, 0.500 ms porch, R, G, B of 235.000 ms each.
- PD modes: section "PD Modes", p. 9-10. VIS PD50 93, PD90 99, PD120 95,
  PD160 98, PD180 96, PD240 97, PD290 94. Lines 256 (PD50, PD90), 400
  (PD160), 496 (PD120, 180, 240), 616 (PD290). Scan (each of Y, R-Y, B-Y):
  91.520, 170.240, 121.600, 195.584, 183.040, 244.480, 228.800 ms. Two lines
  per sync: 20.000 ms 1200 Hz sync, 2.080 ms 1500 Hz porch, Y (odd line),
  R-Y and B-Y averaged for both lines, Y (even line).
- Pixel value: Appendix A, p. 12: Frequency = 1500 + ColorByte × 3.1372549
  (1500 Hz black, 2300 Hz white).
- Y, R-Y, B-Y to RGB: Appendix B, p. 14 (ITU BT.601 scaling):
  R = 0.003906 × (298.082 (Y − 16) + 408.583 (RY − 128)),
  G = 0.003906 × (298.082 (Y − 16) − 100.291 (BY − 128) − 208.12 (RY − 128)),
  B = 0.003906 × (298.082 (Y − 16) + 516.411 (BY − 128)).

Transmit (`protocols/data/sstv`) uses the same document and has the same 14
modes (Messages > SSTV > SSTV TX, or setting `sstv_tx_mode`; default M1). The selection applies to test cards, screenshots and queued
pictures. Each mode is a table of line segments (fixed tone, or a scan of
R, G, B, Y, R-Y or B-Y),
with separate even and odd lines for Robot 36 and PD; RGB to Y, R-Y, B-Y is the
Appendix B forward conversion (p. 14):
Y = 16 + 0.003906 (65.738 R + 129.057 G + 25.064 B),
RY = 128 + 0.003906 (112.439 R − 94.154 G − 18.285 B),
BY = 128 + 0.003906 (−37.945 R − 74.494 G + 112.439 B).
Each scan is 320 pixels wide, also in the PD modes made for 512 to 800: the
pictures sent have at most 320. Scottie has its 9 ms starting sync as an extra
segment after the VIS code. A PD pair is an even line of sync, porch, Y, R-Y and
B-Y, and an odd line of Y alone. Robot 36 and PD cache the even row's R-Y and
B-Y in 640 heap bytes; the following row supplies the other half of both
averages. Rows are read in increasing order, including for file-backed
pictures. The 5.5225 ms sync of SC2-180 is sent as 5.523 ms. Robot 72's second porch is 1500 Hz (p. 6), not 1900.

The document gives no pixel count for Robot modes; the decoder does not need
one, because it samples each scan by time into the output width.

## Interfaces
- `protocols/SSTV/Discriminator` (layer 1, pure): 24 kHz audio in, one
  frequency estimate in Hz out per 8 kHz sample.
- `protocols/SSTV/Decoder` (layer 2, pure, host-testable): frequency
  samples in; VIS detection, line timing, pixel averaging, colour
  conversion; finished rows out by callback (`row`, 8-bit RGB pixels; the
  row queue stores them as RGB565).
- `protocols/SSTV/Modes`: the mode table above (`const`, in flash).
- `OpMode_SSTV` adds RX on `SOURCE_RTX` (mod: ADC; stock: I2S tap, already
  24 kHz), under `CONFIG_SSTV_RX`. A **decoder thread** with its own 1 KB
  stack (allocated while the mode runs, `memprof_registerThread("sstv rx")`)
  opens the input stream and decodes each block itself, as the codec2
  encoder thread does; the rtx thread (512 B) only starts and joins it, so
  it does no per-block work at all. TX stops the receiver; it restarts when
  TX ends. Its stack high-water mark is snapshotted immediately before it
  returns and remains in the report until the next run registers.
- `rtx/sstv_rx` (C): the row queue (4 rows of 160 RGB565 pixels, allocated
  while RX runs) and the receiver status (last VIS code, mode, pictures
  started), behind one mutex.
- Picture: drawn into the framebuffer (`gfx_setPixel`) by the UI thread from
  the row queue, no 40 KB picture buffer (**budget decision**). On the main
  screen in SSTV mode a new picture clears the screen and the rows appear
  as they arrive; the main screen is not redrawn meanwhile. The first key
  press closes the picture, which is then lost. A picture that starts while
  another screen is open is not shown. An unsupported VIS code shows as
  "SSTV VIS n: no mode" on the main screen.

## Signal chain
1. Discriminator: real FIR low-pass at 24 kHz (pass ≤ 2.4 kHz, stop ≥
   5.4 kHz, so nothing folds into 1.1-2.3 kHz), keep 1 sample in 3 (8 kHz);
   mix with a 1700 Hz complex LO (midpoint of 1100-2300 Hz, so VIS bits and
   white are symmetric); complex FIR low-pass (pass ≈ 1 kHz, stop by
   2.8 kHz: the mixer image is at −2.8..−4 kHz); frequency = 1700 +
   atan2 of z[n]·conj(z[n−1]) × fs / 2π. Filters are `Fir<N>` (fir.hpp)
   with `static constexpr` taps.
2. VIS: count samples in the leader band (|f − 1900| < 200 Hz); after
   ≥ 100 ms of leader, a fall below 1500 Hz marks t0, the start of the start
   bit. Ten 30 ms slots are averaged over their middle 18 ms: start and stop
   below 1350 Hz, each data/parity bit 1000-1400 Hz (< 1200 = 1), even
   parity checked. The 10 ms break fails the start-bit check. Image starts
   at V = t0 + 300 ms. A valid VIS during a picture starts a new one.
3. Frames: one or two lines per sync (Robot 36 is described as a two-line
   frame of 300 ms, PD as its native line pair). Each mode is a list of
   scans {offset from sync start, length, channel, line offset, emit}.
   Scottie's frame starts at its sync, so its G and B belong to the next
   line; a virtual frame −1 starting at V − (scan + 1.5 ms) places the first
   G and B exactly, and its R is dropped.
4. Re-timing: the first frame starts from the VIS timing (the stop bit and
   the first sync are one 1200 Hz tone). Each next frame searches ±8 ms
   around its expected start for the window of sync length with the most
   samples below 1350 Hz (centre of the plateau). Found if ≥ 60 % of the
   window: the frame starts there; else the expected start is kept ("noise
   burst: keep the line"). 10 misses in a row end the picture. Positions
   are in 1/256 sample, so a missing sync does not drift. The 1350 Hz
   threshold is the midpoint of the 1200 Hz sync and the 1500 Hz black
   level; the limit of 10 misses is a tuning value. Both happen to equal
   the constants of opengd77-rt3s-experiments `sstvRx.c` (clean-room review,
   docs/reviews/m2-m11-clean-room.md); recorded here as values, verify on
   air.
5. Pixels: each scan is split by time into the output width (160); every
   output pixel is the mean of its samples (box filter, also the anti-alias
   for 320 and 640 px modes). Byte = (f − 1500) × 255 / 800, clamped.
   Rows: source line → row × 128 / lines; the first line of each row is
   emitted.
6. Decoder needs a lookahead for the sync search: a ring of 512 frequency
   samples (int16, 1 KB) and a decode cursor 300 samples behind the newest.

## Speaker
A setting (`settings.sstv_rx_speaker`, Messages > SSTV > SSTV Speaker,
default off) plays the received audio while receive runs: the OpMode
opens `SOURCE_RTX` → `SINK_SPK` beside the decoder's `SOURCE_RTX` →
`SINK_MCU` only while the squelch is open, and closes it for TX. The
squelch is the FM one: the level (0-15) mapped to -127..-61 dBm with 1 dB
of hysteresis, or the tone squelch when an RX tone is set. Decoding never
depends on it: the decoder gets the audio with the squelch closed too. The
MD-UV3x0 audio driver allows the two paths together.

## Picture to the PC
Host link command 0x64 SSTV (MDUV380_HOSTLINK.md 3.3, 3.3a), op byte first:
status (mode, VIS, rows, last row, shown, receiving), one row of the screen
per call read back from the framebuffer (no picture buffer), and the
settings (speaker, TX source) get and set. Event 0x49 SSTV at each picture
start and end. `rtxctl.py sstv-save FILE.png [--wait]` checks that the
picture is shown, reads the 128 rows and writes an RGB PNG (standard
library only); `sstv-status`, `sstv-settings`.

## Picture sink (saver hook)
`sstvRx_setSink()` attaches one `struct sstvRx_sink_ops` {start(vis, mode),
row(row, RGB565 pixels), end()}; the decoder thread calls it for every
picture, whatever the UI shows, outside the queue lock. The file saver
([sstv-save.md](sstv-save.md)) attaches here; its calls must return quickly.

## Memory
Heap while the mode runs: decoder object (~2.5 KB: ring, 4 × 160 B line
channels, one RGB row), discriminator (~0.6 KB of filter history), decoder
thread stack (1 KB), audio blocks (2 × 480 samples, 1.9 KB), row queue
with its sink row (1.6 KB): about 7.6 KB. Static: the queue and sink
pointers, the mutex, the status and the host link event state (80 B of
CCM). The deepest call path of the decoder thread, from
`-fstack-usage`, is about 200 B before an exception frame.

## Hardware facts
8 kHz FM audio is enough: the SSTV band is 1100-2300 Hz and our output is
160 px wide (≥ 0.27 ms per output pixel in Robot 36 Y).

## Edge cases
Slant from clock offset: line re-timing; noise burst: keep the line; mode
not supported: show its VIS code; signal lost: picture ends after 10 missed
syncs, what was drawn stays.

## Tests
Host (`tests/unit/sstv.cpp` and `sstv_rx.cpp`): check TX timing against the
published transmission times, VIS and line tone frequencies; decode our own
encoder in every mode at 24 kHz and compare rows with the downscaled image.
Also test clock offset (500 ppm both ways) and noise. Scottie S1, Robot 36 and
PD 120 are also decoded from a test-side generator built from this spec.
Radio: our TX into our RX.

## Isolation
`CONFIG_SSTV_RX`; `protocols/SSTV/` new files.
