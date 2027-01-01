<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Scan, dual watch, band scope, fox hunt

[Back to the guide](README.md)

## Scan

`*` on the main screen starts a scan. On the memory screen it goes through the
channels, on the VFO screen through the frequencies.

| Key while scanning | Action |
|---|---|
| `*` | leave this channel or frequency out |
| Esc or another key | end the scan |
| PTT | ends the scan and transmits on the start channel, or on the present one (**Scan PTT**) |

Settings are in **Settings > Radio > Scan**. The most useful:

| Entry | Meaning |
|---|---|
| Scan resume | go on when the signal ends, after a time, or never |
| Scan hang | how long it waits after the signal ended |
| Scan low, Scan high | limits of the VFO scan |
| Scan prio., Prio. time | a channel that is looked at again and again |
| Listen FM, DMR ... | time spent on each channel, by mode |

- `*` in the channel list leaves a channel out for good, `#` makes it the
  priority channel.
- A channel can belong to a scan list. The scan then uses only the channels of
  the list of the channel you start from. **Scan list: Off** ignores the lists.

## Dual watch

The radio has two sides, A and B. **MONI + `*`** changes the side, **MONI + `#`**
switches dual watch on. The radio then looks at the other side from time to
time.

- **DW mode**: switch to the other side when it has a signal, or stay and only
  alert.
- **DW PTT**: transmit on the side shown, or on the side heard.
- **DW list**: the number of a [scan list](#scan). Dual watch then also looks at
  its channels, 16 at most. `rtxctl.py scan list 1 3 4 5` makes list 1 of the
  channels 3, 4 and 5.
- **DW look at**: one of them at each interval, in turn, or **All** in one go. One
  has short gaps on the side shown, but with ten channels each is looked at only
  every 15 s. All takes longer each time: up to 2.4 s with 16 FM channels.
- The radio never transmits on a channel of the list: the PTT goes back to the side
  shown first.
- There is one receiver. The side you listen to has short gaps, and the start of
  a call on the other side can be lost.

## Band scope

**Menu > Scope** shows the signal strength around the present frequency, with a
waterfall below.

| Key | Action |
|---|---|
| Up, Down, knob | move the marker |
| 0 | marker follows the strongest signal |
| Enter | centre on the marker |
| 2 | centre on the strongest signal |
| `#` | listen at the marker, again: go on sweeping |
| `*` | clear the peaks |
| 1, 3 | smaller, larger step |
| 4, 6 | fewer, more points |
| 5 | next preset of step and points |
| 7 | waterfall on or off |
| Esc | back |

PTT leaves the scope and goes to the main screen.

**Settings > Scope & Fox > Auto listen** stops at a signal that is 10, 15 or 20
dB above the rest, plays it, and goes on when it ends. This was not tried with
real signals.

The scope shows the level of one frequency after the other. A short signal
between two looks is missed.

## Fox hunt

**Menu > Fox hunt** helps to walk towards a transmitter. It shows the signal now
and the strongest one so far. With GPS it also uses your position. A beep gets
higher as the signal gets stronger.

| Key | Action |
|---|---|
| Enter or 0 | start again from the present level |
| `#` | beep on or off |
| 2 | tone for finding a direction on or off |
| 1, 3 | lower or higher range of the beep |
| `*` | graph of the level, and back |
| Esc | back |

The beep, its volume and the level of the highest tone are in **Settings > Scope
& Fox**. Close to the transmitter use a weaker antenna or your body as a shield:
the meter has an upper end.

**Finding a direction:** press 2. The beeps become a tone without pauses that
uses its whole range for the weakest and strongest signal of the last seconds.
Turn slowly once around with a directional antenna: the highest tone is the
direction. Without one hold the radio at your chest: the lowest tone is when your
back is to the transmitter. Press 0 after you have walked on.

The graph shows the last 1, 5, 15 or 60 minutes (**Fox history**). It is empty again
when you leave Fox hunt. **Fox log: On** writes time, frequency, level and position
to `/log/foxhunt.csv` each second.

## Clearer voice: tones and tone filter

For received voice in FM, DMR, M17 and System Fusion. All entries are in **Tools >
More tools > Settings**, and off as delivered.

| Entry | Meaning |
|---|---|
| Audio low, Audio 1 kHz, Audio high | -4 to 4 steps of 3 dB, for low, middle and high tones |
| Tone filter | takes out a whistle: **Manual** at the set frequency, **Auto** the strongest one it finds |
| Tone filter Hz | the frequency for Manual, 300 to 3000. `*` and `#` change it by 100 |

- **Auto** needs about a second to find a whistle and two to let it go.
- In FM the voice normally goes past the processor of the radio. With one of these
  entries on it goes through it, a few hundredths of a second later.
- While the radio records FM, or the PC records from the USB sound card, FM is
  heard without these filters until the next signal.
- Recordings, the sound for the PC, SSTV and data modes, voice prompts and beeps
  stay as they are.
- It runs on a radio in FM, but nobody has judged the sound yet. If FM gets silent,
  distorted or has an echo with a filter on, set all of them back to 0 and off.

## Finding out about a signal

| Question | Where |
|---|---|
| Is there anything? | Scope, scan |
| Which tone? | Settings > FM > Tone search |
| Which colour code? | DMR Extras > CC finder |
| Who was it? | [Last heard](standby-and-log.md#last-heard), Selcall > Show callers |
| Which data packets? | [Tools > Packets heard](networking.md#ping-and-packets-heard) |
