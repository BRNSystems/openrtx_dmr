<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Parrot repeater

One radio on one frequency repeats what it hears: an over is recorded, and sent
once when the channel is free again (`CONFIG_PARROT`, needs
`CONFIG_VOICE_RECORDER` and `CONFIG_HOSTLINK`). FM, DMR, DMR with Codec2 and
M17. Off by default. Tried on an MD-UV390 Plus in FM (433.5 MHz, 2026-12-31), not in
DMR and M17.

## Settings

Tools > More tools > Relay.

- `parrot`: Off, Until off (off again after the next power-on), Always.
- `parrot_pause`: 0.5, 1, 2 or 5 s between the over and its repetition.
- `parrot_id`: in FM, the callsign (`callsign`) in Morse after the first
  repetition and then every 10 minutes while it repeats.
- `relay_time`, `relay_share`: the longest transmission and the share of time
  on the air, with the choices of `script_tx_time` and `script_tx_share`. One
  budget for all that relays: the parrot and the text gateway.

## What is recorded

The recorder does it (voice-recorder.md): `recorder_watchOvers()` makes it take
received overs also without auto record. A digital over is kept as the received
vocoder frames and sent as they are, with the own ID or callsign as the source;
FM in the format of `rec_fm_format`.

- An over ends after 1 s without voice. With auto record on, this replaces
  `rec_hang`: every over is a file of its own while the parrot is on.
- Without auto record it goes to one of two files, `/rec/parrot1.tmp` and
  `parrot2.tmp`, written over again and again and removed after the
  repetition. Two, so that a short noise does not destroy the one that waits.
- It is cut at the longest transmission: an open squelch cannot fill the flash.

## When it is sent

After the pause and a random time of up to 1 s, so that two parrots do not
start together, once the channel was quiet in three looks 100 ms apart. A newer
over takes the place of the one that waits. It is dropped without being sent
when

- it is shorter than 1 s, or a private call,
- in DMR the PTT would call another talkgroup than the one heard (the reply
  time, `dmr_reply`, decides, dmr-extras.md),
- TX is inhibited in any way: channel for reception only, TX disabled, a screen
  other than the main one, standby; or the radio scans, sweeps or watches two
  channels,
- the share of time on the air does not hold all of it,
- the frequency or the mode changed, or 30 s passed.

A running repetition ends at once when any inhibit comes up, at the longest
transmission, at the end of the share, or when the user presses the PTT.

## Loops

Two parrots must not talk to each other for ever. A repetition by another
parrot is as long as the over it repeats, so the lengths of the last 8 overs
heard and sent are kept for 20 s:

- An over of the length (within 0.4 s) of a kept one is not repeated, unless
  both have the same source, which is a station that speaks twice. FM has no
  source: a second speaker who by chance speaks as long as the one before is
  not repeated.
- If it has the length of the over that waits, another parrot was faster: the
  waiting one is dropped.
- An over with the own DMR ID or callsign, as from a repeater, is never
  repeated.

Whatever these rules miss is held by the share of time on the air.

## Code

`core/relay_tx.h` the inhibits, the quiet channel and the airtime
(`core/script_guard.h`), `core/parrot.h` the rest, run by the host link thread,
its state on the heap while it is on. The main screen shows PAR in the top
bar. `tests/unit/parrot.cpp` checks the limits, the loop rules and that no
inhibit is passed; `tests/unit/recorder_over.cpp` the recording of overs.
