<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Recorder Screen

Branch `recorder-ui`. Spec: [voice-recorder.md](../specs/voice-recorder.md).
Tested in the emulator only; nothing flashed, nothing transmitted.

## Done
- Recorder screen in the main menu: record, pause, play, send (asks
  first), source Mic/Radio, recording list of /rec, time, time left.
- Settings > Recorder from setting ids and the help table
  (`ui_settings_list.c`, reusable for other settings screens).
- Files: Play and Send (TX) on recordings; recorder errors as text.
- Fixes found on the way: WAV recordings never played (the header read
  was 48 bytes, a WAV header with its chunk is longer); RX stops play
  ended every playback while a squelch stayed open, now only a signal
  that starts during the playback ends it.
- Emulator: microphone from /tmp/mic.raw (`emu_tone.py mic`, written by
  `emu_run.sh`), so memos can be tested.

## Not done
- Level bar: needs a level in `struct recorderStatus`.
- FM TX rec (stage 2).

## Radio checks
- Mic memo in each format, play it back; pause and resume.
- Auto record an FM over, play it while the squelch stays open.
- Send a .c2 in M17 (needs approval: TX).
