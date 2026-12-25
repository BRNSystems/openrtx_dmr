<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# rate16k-stall

On the radio (2026-12-25): USB sound on the mic at audio_rate 16 kHz; the
capture started at 41.1 s, the UI last ran at 41.4 s, the watchdog reset
the radio later.

## Read in the code
- At 8 and 16 kHz the input stream is the same (64 kHz ADC, 1280 samples a
  half); 16 kHz differs in the decimator (7-tap float FIR), the 320-sample
  block and the USB ring (x2, upsampling by 3). None of
  them loops or blocks: the audio loop sleeps in the DMA sync, the USB
  interrupt does a bounded copy.
- The UI heartbeat stopped while the main thread traced the stall and the
  rtx thread continued. This alone does not establish why the UI stopped.
- The UI saves settings.ini itself (ui_flushSettings(), 2 s after the last
  change). The same command that set 16 kHz also switched USB sound to the
  mic, which re-enumerates USB (usbSound_refresh()); the PC then opened the
  capture. A save 2 s after the change could coincide with capture. Miosix
  mutexes have no priority inheritance: the UI waiting for the file system
  mutex behind a low priority thread (host link, recorder, log) waits as
  long as that thread gets no CPU.
- An earlier littlefs experiment on a 92 % full 16 MB volume observed 14065
  reads for a save with a 16-byte lookahead, versus about 250 otherwise.
  This is not a measurement of the radio stall.
- Neither the cause nor the effect of the larger lookahead on this stall is
  proven. The rate may be coincidental.

## Done
- trace_step(): the UI loop marks its steps; a stall traces "ui was in
  <step>" (keys, fsm, settings, files, sms, prompts, rtx, render, sleep).
  The step is a best-effort snapshot; for example, "fsm" includes waiting
  for the state mutex.
- The stall watch no longer latches: a thread that comes back is traced
  ("ui back at ...") and the watchdog kicks resume. A real hang still
  resets 16 s after it is seen.
- A settings save of 1 s or more is traced with its time.
- littlefs lookahead 16 -> 128 bytes (+112 bytes of heap per mounted
  volume): 30 saves of a synthetic 45 KB file on a fragmented volume
  (43 % used) read 86637 times, worst
  14496 in one save; with 128 bytes 18567, worst 2667 (512 bytes: the same).

## Radio checks
- usb_sound = mic, audio_rate = 16 kHz, then arecord 20 s; `rtxctl crash`:
  is there a stall, which step, a "settings save N ms"?
- The same at 8 kHz with the mic, and at 16 kHz with the radio as source,
  changing one setting at a time and waiting 3 s before arecord.
- `rtxctl.py df`: how full the volume is.
- Record firmware version, reset/trace output and timing for each run,
  including any recovery before reset. Compare on similarly full volumes;
  the synthetic read counts do not establish radio latency.
