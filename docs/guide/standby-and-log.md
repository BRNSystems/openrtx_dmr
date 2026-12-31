<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Standby and event log

[Back to the guide](README.md)

## Staying on with the knob off

Normally the radio switches off when you turn the volume knob to off. With
**Settings > Security > Knob off: Stay on** it goes dark and silent instead and
keeps working.

- It still receives, scans, records, logs, stores messages and runs scripts, as
  you have set them.
- The keys do nothing, the LEDs and the speaker stay off.
- **It does not transmit**, whoever asks: PTT, PC, scripts, automatic answers.
  **Stay on, TX: On** allows it. **Answers** allows only replies to what the
  radio receives, each if its own setting is on: no PTT, no beacons. **TX
  without PTT: Also when dark** ([Transmitting from any
  screen](screens-and-keys.md#transmitting-from-any-screen)) allows all but the
  PTT.
- Turn the knob on, and the screen and the sound are back as they were.

| Setting | Choices | As delivered |
|---|---|---|
| Knob off | Power off, Stay on | Power off |
| Stay on for | 1, 4, 12, 24 h | 4 h |
| Stay on, TX | Off, On, Answers | Off |
| When dark, do | Nothing, Scan, Dual watch, Script | Nothing |
| PIN after dark | Off, On | Off |

**When dark, do** starts a scan, dual watch or the script `/scripts/dark.rtx`
as the radio goes dark, and ends it when you turn the knob on. Leave the radio
on its main screen for scan and dual watch: from a menu they do not start.

**PIN after dark** asks for your PIN (**Settings > Security > PIN**) when the
radio comes back. It does nothing if no PIN is set.

Five minutes before the time is over the radio notes it in the
[text log](#text-log).

Things to know:

- **The radio looks switched off but is not.** Do not use this setting where a
  radio must be off, such as in an aircraft.
- The battery goes on draining. The radio cannot measure it in this state, so it
  ends by time, not by the charge.
- The knob was tried by hand on one radio. How long the battery lasts was not
  measured.

## Dark with the knob on

**Settings > Security > Blackout: Everything** is for a radio that works unseen,
for example as a recorder or a data station. 30 s after the last key it goes
dark and silent, as with the knob off, but without a time limit. It does so
again after being switched on. **Hold the menu key for 2 s to light it up.**
"Stay on, TX" says here too what it may transmit.

## Saving the battery

**Settings > Security > Battery save** lets the receiver sleep on a quiet
channel: **When dark** (knob off, or dark), or **Always**. As delivered it is
off. After 5 s of quiet it is off for the **Off time** (0.2 to 2 s), then looks
for a signal above the squelch for a moment.

The start of a call is lost, and a short message may be lost completely. In a
test at 0.2 s calls in four modes were all heard; at 2 s a DMR call of 1.7 s was
missed. Scan, dual watch and VOX keep the receiver on. How much it saves was not
measured.

## Safe power-on

**Settings > Security > Safe power on**, for the first 10 s to 5 min after
switching on (**Safe for**):

- **No TX**: only your PTT transmits. Beacons, answers, relay, scripts, VOX and
  the PC wait.
- **Quiet**: the volume stays at **Safe volume** at most, wherever the knob is.
- **Both**

The top bar counts the seconds. The first press of the PTT ends it.

## Power off when idle

**Settings > Security > Off when idle** switches the radio off after 10 minutes to
8 hours without use. Keys, the knob, transmitting and the PC count as use, and
received signals too if **Signals count** is on. With an open squelch the radio
then never goes off. It warns one minute before; any key keeps it on.

**Not tried on a radio.** With the knob still on, the radio may start again by
itself. If it does, leave this off.

## Event log

The radio notes every transmission, every reception and every message: time,
mode, frequency, length, power or signal strength, and in digital modes who
called whom. Overs shorter than half a second are left out.

It is **on** as delivered. **Settings > Radio > Logging > Event Log** switches it
off. The log can show others who you talked to: think of it before you lend the
radio or give a copy of its files away.

The files `/log/events.bin` and `/log/events.old` keep 512 entries each. Read
them with:

```
scripts/rtxctl.py events read --count 20
scripts/rtxctl.py events watch
scripts/rtxctl.py events clear
```

After each over the main screen shows its length and levels, see
[Over reports](more-tools.md#over-reports).

Set the clock first (**Settings > Time & Date**, or GPS), otherwise entries have
no useful time.

## Last heard

**Menu > Last heard** shows the latest different callers, newest first, from the
newest 64 entries of the event log. On the PC: `rtxctl.py events heard`.

In FM a caller only appears if an ID was sent and
[Show callers or Data IDs](voice-modes.md#selective-calls) is on.

**Enter** on a station shows what you can do with it. None of it was tried on
the radio.

| Action | For | What happens |
|---|---|---|
| Call | DMR, M17 | the next PTT calls this station |
| Message | DMR, M17, APRS | a new message to it |
| Call alert (TX) | DMR | transmits at once: the other radio rings |
| Save contact | DMR, M17 | the editor with a new contact, or with the one it is already |

Call and Call alert use the channel you are on, which must have the mode of the
station. "Other frequency" means that you heard it on another one.

## Text log

A second log holds technical notes of the firmware, for finding faults. It is in
`/log/current.txt` and, after the file is full or from before, in
`/log/previous.txt`.

```
scripts/rtxctl.py log
```

**Settings > Radio > Logging** sets how much is written and when. Nothing is
written while the radio transmits. As delivered it also waits while a signal is
received.
