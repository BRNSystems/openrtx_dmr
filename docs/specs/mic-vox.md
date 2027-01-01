<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# VOX on the microphone

In FM, speech keys the transmitter without the PTT. Off by default: it
transmits by itself.

Settings > FM, or `settings.ini`:

- **VOX (TX)** (`vox_level`, 0 to 9): 0 is off, 1 needs loud speech, 9 hears the
  quietest.
- **VOX hang** (`vox_hang`: 0.5, 1, 2 or 3 s, 1 s by default): the silence after
  which the over ends.

## How it works

- `core/mic_vox.c` reads the microphone through the audio loop
  (`core/audio_loop.h`) while the radio waits. Three 20 ms blocks in a row above
  the level count as speech, so a click does not key. The start of the first
  word is therefore not sent.
- It never listens to its own speaker: not while the squelch is open, a voice
  prompt or a beep plays, or anything transmits. After each start of the
  microphone it waits 0.5 s for it to settle.
- An over keyed by speech goes through the MCU, as with `rec_fm_tx`, to hear
  where the speech ends. An over keyed by the PTT is as before, and does not key
  the VOX after it.
- TX disabled, a channel for receiving only, a running scan while it seeks and
  Lock PTT with locked keys stop it as they stop the PTT.
- The over ends at the TX timer, or after 3 minutes when the timer is off. It
  keys again only after a second of silence, so a noise that goes on does not
  transmit for ever.
- No MDC1200 ID is sent at the start of such an over.

## With other users of the audio

- The loop gives way: the recorder and the USB sound card take the microphone
  when they need it. While a PC records from the USB sound card, the VOX does
  not work.
- The caller ID (5-tone, MDC1200, FleetSync) and the VOX take turns: the caller
  ID gets the received audio once the squelch opens, some 30 ms later than
  without the VOX.
- The microphone and its amplifier stay on while it listens, which costs
  battery; not measured.

## Levels

Mean of the samples of a block, from one recording made on an MD-UV390 Plus:
silence 5 to 20, speech 170 to 500. The levels go from 1500 (1) to 60 (9). They
want a check on the radio, in a car and with the external microphone.
