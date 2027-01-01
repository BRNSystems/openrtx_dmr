<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Screens and keys

[Back to the guide](README.md)

## Main screen

There are two main screens. **Esc** switches between them.

- **VFO**: any frequency. Type it with the digits.
- **Memory**: the stored channels.

From top to bottom the screen shows the status line (clock, mode, battery), the
channel or frequency, a line with the details of the mode, and the signal meter
with the squelch level. While you transmit, a line shows the power, the battery
voltage and the time.

| Key | Action |
|---|---|
| Enter | menu |
| Esc | VFO or memory |
| Up, Down, channel knob | next step or channel |
| 0 to 9 | type a frequency (VFO) |
| `*` | start a scan |
| 0-9, `*` | with the PTT held: DTMF in FM |
| `#` | with the PTT held: 1750 Hz tone in FM; in M17: type the destination |
| F1 | Messages, see below |
| PTT | transmit |

The first key press on a dark screen only lights it.

**Settings > Display > Home screen** chooses a larger frequency or a larger
channel name.

As delivered the PTT works only on a main screen. In a menu it does nothing,
except in SSTV mode, where it sends the picture from any screen.

## Transmitting from any screen

Two settings in **Settings > Radio > TX & shift** change that. Both are off as
delivered.

| Setting | Choices | What it is for |
|---|---|---|
| PTT in menus | Off, On | The PTT, also that of the PC and VOX, transmits whatever is on the screen |
| TX without PTT | Main screen, Any screen, Also when dark | Messages, answers, beacons, files, scripts, games: all that no PTT starts |

- The radio transmits on **the channel of the main screen**, not on what a menu
  shows. A "TX" in the top left corner tells that it transmits.
- If you press the PTT while you type a frequency, what you typed is dropped
  and you talk on the channel in use.
- **Any screen** also sends with locked keys and while the radio asks for its
  PIN. **Also when dark** sends with the knob off or the radio dark, whatever
  [Stay on, TX](standby-and-log.md#staying-on-with-the-knob-off) says: the
  radio is then not silent in the dark.
- They switch nothing on: beacons, answers and the like still need their own
  setting.
- The PTT stays blocked by the PIN and by Lock PTT. Nothing is sent on a
  receive-only channel, in the scope, on the channel of a schedule, or with a
  converter that has no TX.

## F1

| Press | As delivered |
|---|---|
| short | opens Messages. When **Voice** is louder than Beep, it repeats the last spoken prompt instead |
| long | opens Messages |

**Settings > Accessibility > F1 short** and **F1 long** give the key another
action: None, Scan, A/B, Dual watch, Scope, Recorder, TX power, Mode,
Bandwidth, Key lock, Macro menu, Voice, Call alert, Radio check, Emergency,
Summary, Sql up, Sql down, Next step, APRS emergency or DMR listen all. Summary speaks what is
set on the channel. Sql up, Sql down and Next step change the squelch and the
tuning step. DMR listen all plays every call of the frequency, whatever its
talkgroup, colour code and timeslot: on F1 long while you hold the key, on F1
short until the next press. Call alert, Radio check, Emergency and
[APRS emergency](data-modes.md#aprs) transmit. **Long press** on the same page
sets how long a long press is.

## MONI macros

Hold **MONI** and press another key. With **Settings > Accessibility > Macro
Latch** on (as delivered) a long press on MONI keeps the macro menu open. MONI
or PTT closes it.

| MONI + | In FM | In DMR |
|---|---|---|
| 1 | tone off, send, receive, both | timeslot |
| 2, 3 | tone down, up: CTCSS, then DCS, then inverted DCS | colour code down, up |
| 4 | bandwidth 12.5 or 25 kHz | |

These work in every mode:

| MONI + | Action |
|---|---|
| 5 | next mode: FM, CW, SSTV, RTTY, POCSAG, OOK, APRS, M17, DMR, DMR2, YSF, NXDN, DSTAR, P25, SONDE |
| 6 | transmit power |
| 7, 8 | squelch down, up. Held: set the squelch from the noise now on the channel |
| 9 | key lock |
| 0 | VFO: repeater shift off, plus, minus. Channel: as stored, DIRECT, REVERSE |
| `*` | side A or B |
| `#` | dual watch on or off |
| Up, Down, knob | squelch |
| Enter | save what is tuned [as a new channel](#saving-what-is-tuned) |
| F1 | picture of the screen, stored as `/screens/scrNNNN.bmp` |

- M17, YSF, NXDN, DSTAR, P25 and SONDE are in the mode list only on modified radios.
- **DIRECT** transmits on the receive frequency. **REVERSE** swaps both
  frequencies, so you hear the input of a repeater. Selecting the channel again
  brings the stored values back.
- To unlock the keys, press MONI + 9 again.

## In menus

| Key | Action |
|---|---|
| Up, Down, knob | move |
| Enter | open, change, accept |
| Esc | back |
| `#` held | help on this entry (in all menus, Tools and Games) |

In a help page F1 reads the text aloud if [voice files](recorder.md#voice-prompts)
are on the radio. A few entries have no help.

Changes are used at once and saved about two seconds later. **Settings > Save
Settings** saves now. It reads "Done" when there is nothing to save, and "Save"
until a save, about a second long, is over. Nothing is saved while you transmit:
it is done afterwards.

## Menu tree



```
Menu
|-- Banks, Channels, Contacts      the codeplug, can be edited
|-- Messages
|   |-- New Message, Inbox, Contacts
|   |-- SSTV                       send, receive, saved pictures
|   `-- Settings                   Text PTT, Mesh, Private text, Repeat,
|                                  Send Position, Clear Inbox
|-- GPS                            position, waypoints, trip, repeaters,
|                                  satellites in view
|-- Scope                          band scope with waterfall
|-- Fox hunt
|-- Last heard
|-- APRS                           stations heard
|-- Recorder
|-- Files                          files on the radio
|-- USB Files                      show the files to the PC
|-- USB Network                    be a network card for the PC
|-- Tools
|   |-- Calculator, Ciphers, RF calculations, Unit conversion
|   |-- Diagnostics, Ping, Packets heard, Status by radio, All addresses
|   |-- Web pages, Terminal, IRC
|   |-- More tools               missed calls, over reports, satellites,
|   |                            radar, locator,
|   |                            fixed position, converter, Morse trainer,
|   |                            one-time codes, relay, PACE plan,
|   |                            schedules, net control, profiles,
|   |                            shortcuts, zone places, battery,
|   |                            QR code, audio spectrum
|   `-- Scripts, DMR call
|-- Games
|-- Settings
|   |-- Display, Time & Date, GPS
|   |-- Radio
|   |   |-- TX & shift             offset, power, transmit timer, PTT toggle,
|   |   |                          PTT in menus, TX without PTT
|   |   |-- Scan
|   |   |-- Dual watch
|   |   |-- Logging
|   |   |-- USB & screen
|   |   |-- File transfer
|   |   `-- Modem & debug
|   |-- FM, Selcall
|   |-- DMR, DMR Extras
|   |-- M17, System Fusion         (modified radios)
|   |-- NXDN, D-STAR               (modified radios)
|   |-- RTTY, POCSAG, CW
|   |-- OOK Remotes, Scope & Fox
|   |-- Recorder, APRS
|   |-- Security, Accessibility
|   |-- Save Settings, Default Settings
|   `-- Bootloader
|-- Info, About
`-- Help                           key map
```

What each setting does is in the [settings reference](settings.md). The key map
under **Help** on the radio is shorter than this page.

## Editing channels, contacts and zones

Open **Menu > Channels**, **Contacts** or **Banks**.

| Key in the list | Action |
|---|---|
| Enter | use the entry |
| F1 | edit it |
| 1 | add a new one |
| 2 (channels) | add one with [what is tuned now](#saving-what-is-tuned) |
| 0 | [find by name](#finding-by-name) |
| 9 | delete it (Enter confirms, Esc keeps it) |
| `*` (channels) | leave it out of scans, marked `x`; again: scan it |
| `#` (channels) | make it the priority channel, marked `P` |

A channel marked `-` was deleted from the scan with `*` while scanning.

In the editor Enter changes the selected field, and **Save** at the end of the
list writes the entry. Esc leaves without saving.

| Field | How to enter |
|---|---|
| numbers | digits; `#` deletes a digit; Up and Down step |
| frequency | digits, `*` is the decimal point; Up and Down go one VFO step |
| choice | Up and Down |
| name | the digits as on an old phone |

In the lists of a zone, an RX group or a scan list, 1 adds a member, 9 removes
it, and `*` and `#` move it up and down. Enter keeps the list, Esc drops the
change.

A DMR contact has a **Timeslot**: As channel, 1 or 2. Calling a contact with a
timeslot of its own also uses that slot, until you choose another target or
press MONI + 1. Choosing it as the contact of a channel sets the timeslot of the
channel, which you can still change.

Many channels are quicker on the PC, as [CSV files](files.md#codeplug-as-csv).

### Saving what is tuned

**MONI + Enter** on a main screen opens the editor on a new channel, filled with
what is tuned now: frequencies, mode, tones, bandwidth, power, and the DMR or M17
values. Change the name if you like and choose **Save**. If a zone is in use,
**Add to zone** puts the channel at its end. Esc saves nothing.

A DMR target you typed is not saved with it: a channel calls a contact.

### Finding by name

**0** in one of the three lists opens the search. Type a part of the name with the
digits, as on an old phone; small and capital letters are the same.

| Key | Action |
|---|---|
| Up, Down, knob | choose among the entries found |
| Enter | use the entry |
| F1 | edit it |
| Esc | delete a letter; without letters, back to the list |
| Esc held | back to the list |

The search shows the first 100 entries it finds, from the whole codeplug. The
lists themselves show 256.

## Going to a channel by number

On the main screen with a channel, type its number: the one shown before the
name, in the zone if one is in use. The radio shows the name of that channel, or
`?` if there is none, and goes there 2 s after the last digit. Enter goes at
once, `#` deletes a digit, Esc cancels. **Settings > Accessibility > Channel
digits** changes the time, waits for Enter, or switches it off.

With the PTT held, digits are still DTMF tones.

A digit that is **held** runs its [shortcut](more-tools.md#shortcuts), if you gave
it one.

## Locks

All in **Settings > Security**:

- **Auto key lock** locks the keys after 10 s to 5 min. **Lock PTT** locks the
  PTT with them. MONI + 9 unlocks.
- **PIN**: 4 to 8 digits asked at power-on. Until then the radio receives but
  does not transmit, unless **TX without PTT** lets it send by itself. It is a
  lock against casual use, not security: the PIN is readable in the settings
  file over USB.
- **Receive only** stops every transmission: PTT, answers, beacons, the PC,
  scripts, the network. Any of them may switch it on, but only the keys of the
  radio switch it off. Pressing the PTT shows where. A reset of the settings
  keeps it.
- **Auto TX, minute** and **Auto TX, hour** limit how often the radio
  transmits by itself, all functions together: 10 and 120 as delivered. What
  you send is not counted, nor are file transfers and network services.
- **Blackout** keeps the LEDs, or the LEDs and the screen, dark.

**Settings > Accessibility > Volume lock** fixes the volume so the knob cannot
change it by accident.

**Volume steps**, **Volume range** and **Volume low half** in the same menu make the
knob finer. The audio chip has 62 levels of 1.5 dB over 91 dB, much of which
nobody hears. A range of 45 dB spreads the part you use over the whole turn.
**0.5 dB** adds a second gain of the chip for three times the levels; if the volume
then goes up and down by turns, go back to 1.5 dB. **Reversed** is for a radio that is
loud just after off and quietest at half a turn.

## Night theme and boot picture

**Settings > Display**:

- **Night theme on** changes the colours at night: **By the clock** between the hours
  **Night from** and **Night to**, or **By the sun** from sunset to sunrise at your
  position. **Night theme** is the one used then. The clock must be set.
- **Boot screen: Picture** shows `/config/boot.bmp` at power-on, for **Boot
  time**. 160 x 128 is best, other sizes are scaled. Without the file the logo is shown.
