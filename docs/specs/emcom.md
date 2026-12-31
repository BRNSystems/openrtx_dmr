<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Emergency communication tools

Menu > Tools > More tools: a PACE plan, times to listen, and the list of a net
control station (`CONFIG_EMCOM`, needs `CONFIG_FIELD_TOOLS` and
`CONFIG_SCRIPT`). None of them ever transmits. Nothing happens without their
files.

## Where to tune

The same text in the files of both tools (`core/tune_target.h`):

| Text | Tunes to |
|---|---|
| `#12` | channel 12, as numbered in `channels.csv` |
| `145.500` | that frequency in MHz, with a point, simplex FM in the VFO |
| `433.4500 dmr` | the same in another mode, by its name in `channels.csv` |
| `Local net` | the channel of that name, in any case; the first one of several |

A channel is opened in the channel mode with all channels, not the zone in use.

## PACE plan

Primary, Alternate, Contingency, Emergency: what to try next when a way does
not work. `/config/pace.txt`, a way a line: `letter,where,note`. The letter is
P, A, C or E, or the whole word; the note may be left out. Fields with a comma
are quoted as in CSV; `#` at the start of a line begins a comment. A second line for the same
way is refused. Notes hold 47 characters.

The screen lists the four ways. Enter shows one with its note, Enter again
tunes to it. F1 reads the way aloud, with the words of the word file
([read-aloud.md](read-aloud.md)); others are spelled, among them the words
Primary, Alternate and Contingency.

## Schedules

`/config/schedule.txt`, a slot a line: `time,days,minutes,where,note`.

- Time as the radio shows it: local, UTC with the time zone 0.
- Days: `daily`, or days and ranges: `mon-fri sun`.
- Minutes: 1 to 1440. A slot past midnight belongs to the day it began.
- `where` may be empty: then there is only the reminder.

The file is read once a minute while a setting below asks for it, so a change
from the PC counts at once. Nothing of it stays in memory. Without the clock
nothing happens.

| Key | Menu | Values | Default |
|---|---|---|---|
| `schedule_alert` | Alarm | Off, Screen, Beep | Beep |
| `schedule_tune` | Tune on alarm | Off, On | Off |

**Reminder:** a line over the bottom of any screen with the time and the note, until
a key is pressed or the slot ends. It lights the display, unless the blackout
keeps it dark. The beep waits until nobody is heard and nothing is sent.

**Tuning:** the radio goes to the channel of the slot, and back when the slot is over.

- It goes and comes back only after 5 s without a signal, a transmission or a key,
  from a main screen where nothing is being typed. It waits as long as
  the slot lasts, and to come back as long as needed. It waits too while a
  satellite is followed, the roaming searches, dual watch is on the other side or a
  message waits to be sent.
  With the squelch always open it never goes.
- **While it is there nothing is transmitted**, neither by the PTT nor by
  the radio itself: `state.scheduleAway` counts as `txDisable`.
- The top line says "until 19:30". Enter stays on the channel, which is then
  tuned as by hand and can transmit. Esc goes back. Any other key goes
  back first, and then does what it always does; only the macro menu (MONI)
  works on the channel of the slot. The PTT only shows what to do.
- A scan is stopped before, and goes on after.
- When the PC or a script changes the channel meanwhile, starts a scan or swaps the
  sides of dual watch, the radio goes back first, as for a key. Settings saved or
  read by the PC do not end the slot.
- What is stored as the VFO is the user's own, also when the radio is switched
  off meanwhile.
- Slots that overlap: the earlier one is kept to its end, then the later one for
  the rest of its time. Of slots that begin together only the first tunes.
- A channel tuned from the PACE plan or the list of schedules ends the waiting
  of a slot: the radio does not leave it for one that has begun already.
- Switched on during a slot, the radio treats it as if it began now.

**Standby and dark:** tuning goes on in the dark if a main screen was
left open; recordings are then of the channel of the slot. The display stays dark and
the speaker silent; the reminder is there when the radio is lit again, if the slot still
runs. "When dark, do: Scan" waits until the slot is over.

## Net control

The stations of a net in `/nets/current.csv`:
`number,station,state,time_utc,heard_utc`, at most 60. States: in, traffic,
priority, left. The number is the order of the check-ins, the first time that of
the first one, the second when the station was heard last. A file of before
without the last column is read too.

- `*` types a callsign or DMR ID, `#` picks one of the last heard (the event
  log). A station that is in the list already is selected; one that had left is in again.
- Enter goes to the next state, `9` takes the station out.
- The title counts: "12 in, 2 tfc" are those who have not left and those of them with
  traffic or priority. The rows say tfc and prio, the file the whole word.
- `0` begins a new net, after asking: Enter keeps the old one as
  `/nets/20261231-1902.csv`, named by the first check-in, `9` deletes it.
- The file is written 2 s after the last key, not during a transmission, and on
  leaving.

**Who went quiet:** a station that has not left and was not heard for the time of
`roll_quiet` (Off, 5, 10, 15, 30, 60 min; 30 min as delivered) shows "in q 42m", the
minutes, in place of its time, and the title counts them: "12 in, 2 tfc, 1 quiet".

- Heard is: the check-in, an over in the [event log](event-log.md) from this
  callsign or DMR ID (a DMR ID also counts for the callsign the user list has for
  it), a change of the state by hand, and the key `1`, for FM without IDs.
- `3` goes to the next quiet one, to call it.
- The log is followed while the tool is open; on opening, its newest 64 records
  are looked at, so nothing is lost by leaving the tool.
- Times heard alone are written every 5 minutes at most, to spare the flash.
- Without the clock nobody is quiet.

## Code

`core/tune_target.h`, `core/pace.h`, `core/schedule.h`, `core/roll_call.h`: files
and rules, without the radio; `ui_pace.c`, `ui_schedule.c`, `ui_rollcall.c`: the
screens, and in `ui_schedule.c` what runs in the background. The host link has no
commands of its own for them: the files are read and written with its file commands;
`rtxctl.py net-control` prints the list with the quiet ones. Scripts
have `AT` for times and got no event.

`tests/unit/emcom.cpp`; the screens and the tuning in the emulator.
On an MD-UV390 Plus, 2026-12-31: the PACE plan, the schedules with TX blocked, net
control.
