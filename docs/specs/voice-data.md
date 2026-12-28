<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Voice Prompts on the Volume

The clips of the voice prompts take 118 KB, over a tenth of the firmware's
flash, and only those who use speech need them. On the MD-UV380 family they
are an optional file on the radio's 16 MB volume.

## Files
| Radio                | Repository         | For                              |
|----------------------|--------------------|----------------------------------|
| `/voice/prompts.vpc` | `voiceprompts.vpc` | the voice prompts                |
| `/voice/words.vpw`   | `voicewords.vpw`   | reading help, [read-aloud.md](read-aloud.md) |

Copy them with USB Files, or `scripts/rtxctl.py voice`. They are used from
the next prompt on; no restart is needed. Then choose the voice level in
Settings > Accessibility: a radio that starts without prompt data sets the
level to Beep.

Without the files the radio beeps as it does at level Beep.

## Where the clips come from
The first of these with a valid header and a whole table:

1. `/voice/prompts.vpc`, on targets with `CONFIG_VP_VOLUME`. A file there
   also replaces clips linked into the firmware, for another voice or
   language.
2. On Linux, `voiceprompts.vpc` in the working directory.
3. The image in the firmware. Targets with no volume always have it. The
   MD-UV380 family has it when built with
   `-Dvoice_prompts_in_flash=true`.

The data is opened when a prompt starts and closed when it ends, so the
volume can be unmounted or formatted in between. The table stays in the file
and is read entry by entry.
