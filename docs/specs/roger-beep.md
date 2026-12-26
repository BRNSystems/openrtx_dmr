<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# FM Roger Beep

## Behaviour
When the user lets go of the PTT in FM, the radio keeps the carrier and
sends a short tone pattern before it unkeys, so the other side hears the
over has ended. The microphone is off while the pattern plays. After the
pattern comes the tone tail (`tone-tail.md`) if it is on, then the carrier
drops.

- Pressing the PTT again during the pattern cuts it and the microphone is
  back at once; the carrier never drops.
- The TX timer ending the over, TX disabled, or the mode changing drop the
  carrier without a beep: the beep marks an over the user ended.
- An over that sends a recording (`voice-recorder.md`) or the PC's audio
  ends with the beep too, when the recording or the VOX ends.

## Patterns
Setting "Roger beep" in the FM settings, a 3-bit field (default Off). The
patterns are our own choice; every note is a pure tone from the radio chip:

| Value | Name    | Notes (Hz / ms; 0 Hz is a silent gap)            | Length |
|-------|---------|--------------------------------------------------|--------|
| 0     | Off     | -                                                | 0      |
| 1     | Beep    | 1000/150                                         | 150 ms |
| 2     | High-low| 1200/90, 800/90                                  | 180 ms |
| 3     | Rising  | 800/60, 1000/60, 1200/60                         | 180 ms |
| 4     | K       | Morse K at 20 WPM, 1000 Hz: 180, gap 60, 60, gap 60, 180 | 540 ms |
| 5     | Chirp   | 600/30, 900/30, 1200/30, 1500/30                 | 120 ms |

OpMode_FM wakes when a note ends (selcall.md, Timing), so lengths are exact;
they are multiples of 30 ms from the first version, when it could not.

Values 6 and 7 are kept; read from saved settings they mean Off.

## Signal
On the MD-UV3x0 the AT1846S has a tone generator that the TX modulator can
take in place of the microphone; the 1750 Hz burst uses it already
(`AT1846S::enableTone()`: register 0x35 holds the tone 1 frequency in
0.1 Hz, register 0x3A bits 14:12 select tone 1 as the TX source). A note is
the frequency written to 0x35; a gap writes 0, the source stays the tone
generator, so the microphone stays out. At the end the source goes back to
the microphone (`AT1846S::disableTone()`). The tone level is the chip's,
the same as the 1750 Hz burst: verify the deviation on the radio (about
2.5 kHz wanted on a 12.5 kHz channel).

## Interfaces
- `core/roger_beep.h`: `rogerBeep_note(pattern, step, &note)` gives the
  frequency and length of note `step`, false past the last one; pure, unit
  tested.
- `interfaces/radio.h`, targets with `CONFIG_ROGER_BEEP`:
  `radio_setTxBeep(freqHz)` puts the tone generator on the TX audio at that
  frequency (0: silence), `radio_endTxBeep()` gives the microphone back.
  Both act only while transmitting.
- `rtxStatus_t.rogerBeep` (3 bits, under `CONFIG_ROGER_BEEP`), filled by
  the UI thread from the setting.
- `OpMode_FM`: at PTT release, before the tail, `startBeep()`; while it
  runs, `updateBeep()` steps the notes by tick, one note change per call
  (enter, do one thing, leave).
- Setting `roger_beep` in the settings table (host link, CSV, help text).
- Settings: `rogerBeep : 3` takes three of the reserved bits after
  `toneSearchTx`; old saved settings hold 0 there, which is Off.

## Cost
About 0.5 KB of code, the pattern table in flash, three bytes of state in
OpMode_FM.
