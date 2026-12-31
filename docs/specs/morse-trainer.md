<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Morse trainer

Menu > Tools > More tools > Morse trainer (`CONFIG_MORSE_TRAINER`, needs
`CONFIG_CW`): the radio sends a letter as beeps, the user types it. Only the
speaker is used; nothing is transmitted.

- Letters and digits in the order of the Koch method as commonly published
  (K M R S U A P T L O W I N J E F 0 Y V G 5 Q 9 Z H 3 8 B 4 2 7 C 1 D 6 X),
  without the punctuation marks: 35 lessons, lesson n has the first n + 1.
  Up, Down and the knob change the lesson and begin again.
- A digit key types the characters of the lesson written on it, the next one at
  each press: 2 is A, B, C, 2. Enter answers, `#` sends the letter again. Enter
  without a letter counts as not known.
- The answer is shown (longer when it was wrong), then the next letter comes.
  The one got wrong last comes again soon, one time in three.
- The score counts from the start of the lesson; nothing is stored but the
  lesson, `cw_train_lesson`.
- `cw_train_speed`: 8, 12, 16 or 24 words per minute, tone 700 Hz. The sound is
  that of the key beeps (`vp_tone()`), which changes every 25 ms, so a dot is 6,
  4, 3 or 2 of these ticks. Slow drawing may stretch an element by a tick.

`core/morse_trainer.h` the exercise, `cw_encode()` the elements, `ui_morse.c`
the sound and the screen. `tests/unit/morse_trainer.cpp`. **Not heard on the
radio.**
