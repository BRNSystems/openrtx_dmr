<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Reading Help Aloud

## Behaviour
The voice prompts read the help pages (`#` held on a settings entry,
Menu > Help): the title, then the text.

- Voice level Medium and High: the page is read when it opens. Low: F1
  reads it. Off and Beep: nothing is spoken.
- F1 stops the reading, and starts it again from the title.
- Closing the page (Esc) or the PTT ends it. Scrolling does not.

## Words
A help text is far too long to be spelled, and a clip per text would be
over 400 KB. The texts share fewer than 1000 words, so each word is one clip
and the text is said word by word. It has no sentence melody, but it can be
understood, and any text made of these words can be read.

The clips are in `/voice/words.vpw` on the radio's volume, about 240 KB,
because the firmware's flash does not have the room. The file is
`voicewords.vpw` in the repository. Copy it with USB Files, or:

    scripts/rtxctl.py put voicewords.vpw /voice/words.vpw

Without it the help pages are silent and everything else works as before.

`scripts/vpc_tool.py words voicewords.vpw` makes it, with espeak-ng, sox and
c2enc. Its words are those of the settings help, the key map and the English
menu strings, plus 0 to 100; `scripts/test_vpc_tool.py` fails when a text
gains a word the file does not have.

## Splitting a text
- A word is a run of letters and digits, with an apostrophe inside allowed;
  case does not matter. A word the file does not have is spelled with the
  letter and digit prompts.
- `*`, `#`, `%` and `+` are spoken, `-` before a number as "minus", `.`
  inside a number as "point".
- `.`, `:` and a new line pause for 240 ms, other punctuation for 120 ms.

## File layout
Little endian.

| Offset | Size | Field                                          |
|--------|------|------------------------------------------------|
| 0      | 4    | magic, "OVWD"                                  |
| 4      | 2    | version, 1                                     |
| 6      | 2    | record size, 28                                |
| 8      | 4    | number of records                              |
| 12     | 2    | CRC-16/CCITT (start value 0) of bytes 0-11     |
| 14     | 2    | 0                                              |

Records, ascending by word in byte order: clip offset from the start of the
file (4), clip length (4), word in lower case padded with NULs (20). The
clips follow, Codec2 3200 frames of 8 bytes (20 ms) with no header.

The radio finds a word by binary search in the file, so it needs no memory
for an index, and keeps the file open only while it reads aloud.
