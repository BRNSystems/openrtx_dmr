<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Recorder and voice prompts

[Back to the guide](README.md)

## Recorder

**Menu > Recorder** records what you hear, or the microphone. Files go to
`/rec`. Recording other people is restricted in many countries.

| Key | Action |
|---|---|
| 0 | source: Radio or Mic |
| Enter | start, stop |
| `*` | pause |
| `#` | play the selected recording, stop |
| Up, Down | select a recording |
| 5 | send it over the air: Enter yes, Esc no |

**Settings > Recorder > Auto record** makes a file for every over. It is off as
delivered. **Auto FM, M17, DMR, YSF** choose the modes.

### Formats

| Format | File | Size | Good for |
|---|---|---|---|
| Codec2 | `.c2` | 1.4 MB an hour | long recordings, sending in M17 |
| AMBE+2 | `.amb` | 1.6 MB an hour | sending in DMR |
| WAV 16-bit | `.wav` | 58 MB an hour | best sound, short memos |
| WAV mu-law | `.wav` | 29 MB an hour | plays on any PC |
| WAV ADPCM | `.wav` | 15 MB an hour | plays on most PCs |

- The radio has about 3.5 MB free with the voice files and user list used in our
  tests. That is over two hours of Codec2, but only about 3.5 minutes of 16-bit
  WAV.
- DMR and M17 calls are stored in the codec of the mode, whatever you choose for
  FM.
- **Min free** stops a recording before the flash is full.
- **Audio rate** 16 kHz helps only for files used on a PC. The receiver passes
  300 to 3000 Hz.
- System Fusion (DN) and NXDN are recorded as DMR is, NXDN only when you start it by
  hand. **Auto YSF** leaves System Fusion out of the auto record. Wide Fusion voice
  (VW) and D-STAR are not recorded.
- **FM TX rec** also records your own FM overs. Your voice then takes another way
  to the transmitter, which was not measured. Off as delivered.

### Sending a recording

The radio must be in FM, M17, DMR or DMR2 on a main screen channel. Files of
another codec are converted. This was not tried on the air.

### From the PC

```
scripts/rtxctl.py rec start --mic
scripts/rtxctl.py rec stop
scripts/rtxctl.py rec ls
scripts/rtxctl.py rec get 2026-12-31_1530_fm.wav
```

## Voice prompts

The radio can speak channels, frequencies, menus and help texts, in English.
The voice needs two files that are not in the firmware:

| File in the repository | On the radio | For |
|---|---|---|
| `voiceprompts.vpc` | `/voice/prompts.vpc` | menus and channels |
| `voicewords.vpw` | `/voice/words.vpw` | reading help pages |

Copy both with:

```
scripts/rtxctl.py voice
```

Then choose **Settings > Accessibility > Voice**: None, Beep, Low, Medium or
High. Without the files you only hear beeps.

- **F1** short repeats the last prompt when Voice is louder than Beep.
- Medium and High read help pages when they open. With Low press F1.
- **Phonetic** spells with words such as Alpha and Bravo.
