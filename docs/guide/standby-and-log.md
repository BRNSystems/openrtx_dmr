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
  **Stay on, TX: On** allows it.
- Turn the knob on, and the screen and the sound are back as they were.

| Setting | Choices | As delivered |
|---|---|---|
| Knob off | Power off, Stay on | Power off |
| Stay on for | 1, 4, 12, 24 h | 4 h |
| Stay on, TX | Off, On | Off |

Things to know:

- **The radio looks switched off but is not.** Do not use this setting where a
  radio must be off, such as in an aircraft.
- The battery goes on draining. The radio cannot measure it in this state, so it
  ends by time, not by the charge.
- It was not yet tried by hand with the knob on a real radio. The settings and
  the logic were.

To be added: the battery saver for reception.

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

Set the clock first (**Settings > Time & Date**, or GPS), otherwise entries have
no useful time.

## Last heard

**Menu > Last heard** shows the latest different callers, newest first, from the
newest 64 entries of the event log. On the PC: `rtxctl.py events heard`.

In FM a caller only appears if an ID was sent and
[Show callers or Data IDs](voice-modes.md#selective-calls) is on.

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
