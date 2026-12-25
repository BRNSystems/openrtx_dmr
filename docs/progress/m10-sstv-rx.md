<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# M10 SSTV RX: Progress

Branch `m10-sstv-rx`, from `m7-stock-rx-tap` at `47a4b655`. Spec:
[../specs/sstv-rx.md](../specs/sstv-rx.md). Built and tested on the host;
nothing run on the radio.

## Done
- [x] docs: spec with the mode timings from Barber's Dayton 2000 paper
  (`2bbe32f8`)
- [x] protocols: `protocols/SSTV/Modes` (`696e1880`), `Discriminator`
  (`f2fe1d5e`), `Decoder` (`b72a02a4`)
- [x] test: `SSTV RX Test` (`969c9461`): pure tones; Martin M1 from
  `sstv.c` (plain, 0.1 % clock offset, noise at -6 dB, signal lost);
  Scottie S1, Robot 36, PD 120 from a test generator; unsupported VIS.
  Mean error < 4 (M1, S1), < 5 (R36, PD 120), < 10 in noise, on 0-255
- [x] rtx: row queue `rtx/sstv_rx` (`cb30ddd5`); RX in `OpMode_SSTV` with a
  decoder thread, `CONFIG_SSTV_RX` (`77297405`)
- [x] ui: picture on the main screen, unsupported VIS code (`c60d4ff8`)
- [x] target: `CONFIG_SSTV_RX` in MD-UV3x0 hwconfig.h (`64210d76`)
- [x] user answers of 2026-12-24:
  - drivers: RX speaker and RX tap paths together on MD-UV3x0
    (`aedf9bf7`)
  - core: setting `sstv_rx_speaker`, appended to `settings_t`
    (`b23e5304`); ui: string `sstvSpeaker` appended to `stringsTable_t`,
    English and Spanish (`56ba31f8`)
  - rtx: picture sink hook and host link status in `rtx/sstv_rx`
    (`0a8637e5`); picture end reported (`273607d5`); speaker path opened
    by the OpMode while receive runs when the setting is on (`cb1e86d3`)
  - ui: "SSTV Speaker: On/Off" in the messages menu (`ced6acf6`); shown
    flag for the host link (`5cc502ce`)
  - core: host link command 0x64 SSTV (op: status, row readback from the
    framebuffer, settings get/set) and event 0x49 SSTV (picture start and
    end, sent whatever the event mask), codes from MDUV380_HOSTLINK.md
    3.3a (`6d59d3ee`); scripts: `rtxctl.py sstv-status`, `sstv-save FILE.png [--wait]`,
    `sstv-settings`, monitor prints the events; tests (`db632f61`)
  - test: decoder thread stack measurement (`b1d4aa34`)
- [x] event 0x49 is sent whatever the mask, like DMR_TX_DONE, so SSTV
  takes no `SET_EVENTS` bit (the mask has three bits left for every
  branch): approved by the user on 2026-12-24
- [x] rtx: the speaker follows the squelch (user, 2026-12-24): open only
  while the RF or tone squelch is open, decoding unaffected (`59ee9519`)
- [x] rtx: synchronize decoder-thread stop/end flags and release the thread
  attributes after creation
- [x] every commit builds `openrtx_linux`, `openrtx_mduv3x0p`,
  `openrtx_mduv3x0p_mod`; `meson test` 38/38; `test_rtxctl.py` OK

## In progress
Nothing.

## Next step
1. Radio checks below (need approval).
2. After M11 lands, in its own branch: save received pictures to the file
   system (see "Picture saver" below).
3. Host link codes are final (0x64, 0x49, from section 3.3a, copied from
   `dc8552df`): nothing to renumber at the merge.

## Stack of the decoder thread
Method:
- Host (`SSTV RX decoder thread stack high-water mark`, in
  `tests/unit/sstv_rx.cpp`): the per-sample path of
  `OpMode_SSTV::receive()` (discriminator, decoder, VIS report, picture
  end, row queue, a counting picture sink, the UI draining the queue) runs
  on a thread given a 64 KB stack with `pthread_attr_setstack`. glibc
  writes its own data about 6 KB down that stack before the thread function
  runs, so the thread repaints the stack below its entry frame (64 B
  margin) and the test reports the depth below the entry. Run with
  `sstv_rx_test '[stack]' -s`. Martin M1, Robot 36 and PD 120 in a row.
  The OpMode itself is not built on Linux (no `CONFIG_SSTV` there), and
  the emulator profiles no stacks, so the existing stack report could not
  be reused; the firmware is unchanged by the measurement.
- ARM: `-fstack-usage` on the `openrtx_mduv3x0p` compile commands
  (method in MDUV380_PROGRESS.md, "Stack analysis").

Results:
- Host (x86_64, `-O0` debug build): **487 B** below the thread function.
- ARM (`-Os`), deepest direct path: `rxThreadFunc` 8 + `receive` 48 +
  `decode` 8 + `Decoder::sample` 8 + `Decoder::decode` 24 + `closeScan` 8
  + `emitLines` 32 + `storeRow` 0 + `sstvRx_pushRow` 32 = **168 B**, plus
  the mutex lock or the sink; the other branch is `Discriminator::sample`
  40 + `atan2f`/`lrintf`, and `inputStream_getData` 40 + the driver wait.
  About 250 B, plus an exception frame of up to 104 B with the FPU.
- Stack set to **1 KB** (unchanged): about 2.8x the ARM estimate with the
  exception frame, and room for a saver's sink calls (which must stay
  small). Confirm with `rtxctl.py stacks` on the radio ("sstv rx").

## Size (against `2bbe32f8`, the branch base)
| Image | flash | CCM (`.data`+`.bss`) |
|---|---|---|
| `openrtx_mduv3x0p` | 419 000 B (+6 020) | 29 136 B (+80) |
| `openrtx_mduv3x0p_mod` | 443 276 B (+6 024) | 34 760 B (+80) |

Heap while SSTV RX runs: about 7.6 KB (decoder 2.3 KB, discriminator
0.6 KB, audio blocks 1.9 KB, row queue with sink row 1.6 KB, thread stack
1 KB). `scripts/size_baseline.json` predates M7, so its "change" column
also counts M7.

## Picture saver (follow-up, after M11)
What it needs from this branch, already in place:
- Hook: `sstvRx_setSink(&ops)` in `rtx/sstv_rx.h`, one `struct
  sstvRx_sink_ops`: `start(vis, mode)`, `row(row, pixels)` with
  160 RGB565 pixels per row (rows 0-127 in order, some may be missing when
  the signal fades), `end()` (complete, signal lost or receive stopped).
  Called on the decoder thread for every picture, shown or not, outside the
  queue lock. The calls must return quickly: the saver should copy rows into
  its own small queue and write from its own thread (flash writes would
  stall the decoder), or keep the file open and write one row (320 B) per
  call only if the file system write is short.
- A menu setting "SSTV: save pictures" (append to `settings_t` and
  `stringsTable_t`, as for the speaker) decides whether the saver attaches.
- Proposed format: 24-bit BMP, bottom-up rows, 160 x 128, 61 494 B
  (54 B header + 128 x 480 B): no compression code, any viewer opens it,
  and the header can be written first with the final size because it is
  fixed. Rows missing at the end are left black. PNG would need deflate
  (zlib or a store-only encoder) on the radio.
- Name: `/sstv/YYYY-MM-DD_HHMM_<mode>.bmp`, mode lower case from the mode
  table (`/sstv/2026-12-24_1530_m1.bmp`), `_2`, `_3` appended if the name
  exists; without an RTC time, a counter (`/sstv/00017_m1.bmp`).
- Host link: the M11 file commands read it back; `sstv-save` stays for
  the screen. A "save pictures" switch would join speaker and TX source in
  the SSTV GET/SET_SETTINGS operations (a third byte; a two-byte SET stays
  valid).

## Decisions
- LO at 1700 Hz, not 1900 Hz: centre of 1100-2300 Hz.
- Robot 36 as a two-line frame; the line parity tone is not used.
- Picture drawn into the framebuffer, no 40 KB buffer; the host link reads
  it back from the framebuffer.
- The decoder thread reads the input stream itself (as the codec2 encoder
  thread does); the rtx thread only starts and joins it.
- The decoder gives 8-bit RGB rows; the queue keeps RGB565.
- UI: a picture takes over the main screen in SSTV mode; the first key
  closes it. A picture that starts while a menu is open is not shown.
- Speaker: open only while the squelch is open (user, 2026-12-24), with
  the FM rule copied into `OpMode_SSTV::squelchOpen()` rather than shared,
  so that the M3 squelch rework (dBm squelch, `m3-signal-dcs`) merges
  without conflict; at that merge, make both use one helper. The decoder is
  never gated. The setting sits in the messages menu next
  to the SSTV source, where SSTV lives on this target (`CONFIG_SMS_HISTORY`).
- Settings: appending a field changes the size of the MDx settings block,
  so saved settings are reset to defaults once at the update, as with every
  appended field.

## Open questions
1. Does the stock I2S tap deliver audio with the squelch closed? (To be
   tested on the radio later; radio check 4.)

## Radio checks (none done; each needs approval)
1. Our SSTV TX (second radio) into this radio, Martin M1: the picture
   appears row by row, colours right, no slant.
2. A Robot 36 / PD 120 picture from a PC (e.g. ISS recording) over the
   air.
3. `rtxctl.py stacks` and `memory` while a picture decodes ("sstv rx"
   stack, heap low water).
4. Both images, stock (I2S tap) and mod (ADC), with the squelch open and
   closed (left open: the user tests the I2S tap with the squelch closed
   later).
5. A key closes the picture; leaving SSTV mode mid-picture does not crash;
   PTT during receive transmits and receive resumes after.
6. An unsupported mode (e.g. Robot 24, VIS 4) shows "SSTV VIS 4: no mode".
7. "SSTV Speaker: On": the signal is heard while the squelch is open,
   silent without signal (squelch closed), also with a CTCSS RX tone set
   (tone squelch); the picture decodes the same with the speaker on or off
   and with the squelch closed (both images). "Off": always silent. No
   click or stall when TX starts.
8. `rtxctl.py sstv-save picture.png` while a picture is shown and with
   `--wait`: the PNG matches the screen; refused when another screen is
   open. `rtxctl.py monitor` prints the SSTV start and end events;
   `sstv-settings --speaker on` changes the menu entry.
