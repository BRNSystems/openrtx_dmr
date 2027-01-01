<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# More tools

[Back to the guide](README.md)

**Menu > Tools > More tools**: tools for use outdoors. Their settings are in
**More tools > Settings**; Enter changes one.

The settings of **Relay** are in Relay itself.

Tried on a radio: the PACE plan, schedules and net control, and **Relay** on the air
(the parrot in FM, the gateway from POCSAG to M17 and back). The others were tested
by programs and in the emulator only.

## Satellites

Shows when satellites fly over you, and corrects the frequency for their speed.
It never transmits.

1. On the PC, download a file of two-line elements (TLE) of amateur satellites.
2. Pick the ones you want and copy them to the radio:

```
scripts/tle_select.py amateur.txt -s ISS -s 27607 -o sats.txt
scripts/rtxctl.py mkdir /sat
scripts/rtxctl.py put sats.txt /sat/sats.txt
```

3. Open **Satellites**. The radio needs its position and the right time.

The list shows the passes of the next 24 hours: name, start, highest elevation
in degrees. Enter shows one: the way over the sky (north is up, east is right),
then start, highest point and end. Below are the direction, the distance and
the frequency shift now.

Enter again follows the satellite: you are back on the main screen, and its
elevation stands in place of the clock. With **Track shift** on RX or RX+TX the
radio also moves the frequency of your channel, in steps of 500 Hz, while the
satellite is in sight. Tune the channel to the published frequency. Do the same
again to stop; at the end of the pass it stops by itself.

On a pass of the ISS `#` tunes the VFO to 145.800 MHz for its SSTV pictures and
`*` for its voice in FM, and follows it. The VFO then only receives, until you
type another frequency. The ISS sends pictures on a few announced days a year.
With Track shift on, the frequency is corrected during a picture too, but in
steps of 2 kHz, as each step leaves a small gap in it: **Settings > Track
pictures** in More tools changes that.

Get new elements every week or two. The radio reads 24 satellites at most.
Very high ones, such as QO-100, are left out.

## Radar

The APRS stations you heard, around you. You are in the middle.

| Key | What it does |
|---|---|
| Up, Down | a smaller or larger range, 500 m to 500 km |
| Left, Right, knob | select another station |
| Enter | north up, or the direction you move in up |

The top line is the selected station. On the right are the range, what is up,
and the distance and direction to the station. An open square on the edge is a
station out of range. The direction needs you to move at 3 km/h or more; when
you stand still, north is up and it says "Standing".

The stations are those of **Menu > APRS**: the last 12 heard since power on.

## Map

A map of your area, with you (large square), the APRS stations heard (small
squares) and your waypoints (open squares). North is up.

| Key | What it does |
|---|---|
| Up, Down | closer, further away |
| 2, 4, 6, 8 | move the map |
| Left, Right, knob | select a point: its name, distance and direction |
| Enter | go to that point |
| 0 | back to you; the map then follows you |

The map is a file you make once on the computer, for the area you want. Then the
radio needs no network:

```
scripts/make_map.py 50.0875,14.4213 20
scripts/rtxctl.py mkdir /gps
scripts/rtxctl.py put area.map /gps/area.map
```

The numbers are the middle of the area and how many km it goes to each side. The
computer downloads the data of that area from OpenStreetMap. If you have an export
of openstreetmap.org, use `--osm map.osm` instead. `--all` adds paths, tracks and
streams. A large city with 6 km to each side takes 160 KB.

Without the file the page shows the points alone. The data is (c) OpenStreetMap
contributors, under the [ODbL](https://www.openstreetmap.org/copyright): keep that
note when you give a map file to others.

## Locator, sun

Your locator with 8 characters, as JO43XN84, and the times of today: sunrise,
sunset, length of the day, dawn, dusk and the highest sun. They are in the local
time set on the radio. Hills are not counted.

## Fixed position

Tell the radio where it is, for use indoors or with the GPS off. The satellites,
the radar, the locator, the waypoints, the APRS stations and the nearest
repeaters then work without a GPS fix. They say "fixed" while they use it. As
soon as the GPS has a fix, that one is used.

- **Lat**, **Lon**: Enter, type degrees with decimals, Enter. `*` is the point,
  `#` the minus sign for south or west, Esc deletes.
- **Take from GPS** keeps where you are now.
- **Without a fix** switches it on and off.

As delivered the fixed position is never transmitted. For a radio that stays in
one place switch on **Settings > Send own position** in More tools: APRS beacons,
the APRS PTT and the position in DMR calls then use it while the GPS has no fix.
Everybody can read it. M17 always needs the GPS.

## Converter

For a converter between the antenna and the radio, for example one that brings
short waves or a satellite band into the bands of the radio. The radio then shows
and speaks the frequency at the antenna.

1. **Offset**: what to add to the frequency of the radio, in MHz. `*` is the point,
   `#` the minus. For a converter that puts 14.2 MHz on 139.2 MHz it is `-125`; for
   one that brings 10489.55 MHz to 432.55 MHz it is `10057`.
2. Typing an offset switches **Use** on. **Shown** and **Tuned** show both
   frequencies of your channel.

- A `C` stands before such a frequency on the screen: `C14.20000`. The voice says
  "Offset" first.
- Type frequencies as they are shown. Above 1000 MHz leave the thousands out:
  `489.5500` for 10489.55.
- **The radio does not transmit** while the offset is used, because its power
  would destroy most converters. PTT shows `Offset: no TX`. Set **TX** to allowed
  only if your converter can take it.
- Channels, scan limits, scripts and the event log keep the frequency of the
  radio. The event log marks it, and `rtxctl.py status` shows both.
- Leave **Track shift** of the satellites off, it does not know the converter.

## Missed calls

Somebody called you and you were not there: private DMR calls to your ID and M17
calls to your callsign that you did not answer within a minute. The main screen
shows "1 missed" in turns with the clock until you look.

The list has the caller and the time; new ones have a `*`. Enter opens a call,
Enter again plays its recording, `9` deletes the entry.

In **More tools > Settings**, **No answer**:

| Choice | What it does |
|---|---|
| Off | nothing |
| List | the calls are listed (as delivered) |
| Record | they are recorded too |

With List there is a recording only if the [recorder](recorder.md) records
received DMR or M17 by itself. The event log must be on. Calls to a group are
never listed.

## Over reports

"How do you hear me?" After each reception the main screen shows a small line
above the meter:

```
4.2 s avg -95 max -88 dBm
```

That is how long the over was, its average level and its strongest one. It comes a
second after the signal has ended. **More tools > Settings > Over report** sets
how long it stays: 5 s as delivered, 10 s, until the next over ends, or Off.

**Over reports** in the menu lists the last 24 receptions with the average level.
Enter shows one: frequency, mode, station, and how far the strongest level is
above the average. More than 10 dB means that the station fades or moves.

The numbers come from the [event log](standby-and-log.md#event-log), which has to
be on. Overs shorter than half a second are left out. In DMR the average is
counted in steps of 2 dB.

## Morse trainer

The radio plays a letter, you type it. Only the speaker is used, nothing is
transmitted.

| Key | What it does |
|---|---|
| 0 to 9 | type a letter: `2` is A, again B, again C |
| Enter | answer |
| `#` | play it again |
| Up, Down, knob | next or previous lesson |

Lesson 1 has K and M, each lesson adds one letter. Go on when you have about 90 %
right. **CW speed** in **More tools > Settings** is 8, 12, 16 or 24 words per
minute.

## One-time codes

The six digits a web site asks for after the password (TOTP), without a phone.

**Warning: the keys are not protected.** They lie readable in a file on the
radio. Whoever holds the radio, or copies its files, can make your codes. The
PIN does not help. Do not use it for accounts that matter, and keep the recovery
codes of the service somewhere else.

Write a file with one account a line: a name, a comma and the key the service
shows when you ask for "manual entry". Copy it to the radio, then delete it on
the PC:

```
Mail,GEZD GNBV GY3T QOJQ
Server,GEZDGNBVGY3TQOJQ,8,60
```

```
scripts/rtxctl.py mkdir /otp
scripts/rtxctl.py put keys.txt /otp/keys.txt
```

The two numbers at the end are the digits and the seconds a code lasts; leave
them out for 6 and 30. Open **One-time codes**, read the warning, Enter, choose
the account, Enter.

The time must be right to about 30 seconds. "GPS time" is good. With "Time of the
radio" in red check the clock if a code is refused.

## Relay

The radio sends again, by itself, what it received. All of it is off until you
turn it on, and PAR stands in the top bar of the main screen while it works.
**You are responsible for what it transmits**: in many countries an unattended
repeater needs a licence of its own.

**Repeat voice** is a parrot repeater. Each over is recorded, and sent once when
the channel is free: put the radio on a hill, and two stations that do not hear
each other can talk. It works in FM, DMR and M17. The channel is the one the
radio is on; stay on the main screen, without scan and dual watch.

- **Until off** ends with the power; **Always** works again after the next
  power-on.
- **Wait** is the time from the over to its repetition. A second station may
  speak meanwhile: then only the newer over is repeated.
- **Longest TX** also cuts what is recorded. **Share of time** is counted over
  five minutes: what does not fit any more is not repeated.
- **CW ID** sends the callsign (Settings > M17 > Callsign) in Morse, in FM only.
- Overs under a second and private calls are not repeated. In DMR the over goes
  to the talkgroup it came from only when PTT would call that one too: set the
  Reply time in Settings > DMR Extras, or the talkgroup as the contact of the
  channel.
- Two parrots on one channel recognize each other by the length of the overs. In
  FM this means that an over exactly as long as the one before is left out.
- The PTT works as always and ends a repetition.

**Hotspot TX** is for a [hotspot program on a PC](networking.md#hotspot): what it
sends goes on the air, within the same limits.

**Repeat text** is a gateway for messages. What the radio receives in the mode
it is on goes out again in another mode, for example from a pager transmitter to
M17.

1. In Messages > Contacts, add a contact with the name **Relay**, the mode the
   messages are to go to, and the address (a callsign, a DMR ID or a RIC). With
   a second one of the same name in the mode you listen in, it works in both
   directions.
2. Set **Text channel** to 0 to send on the same frequency, or to the number of
   a memory channel. DMR always needs a DMR channel here. Type the digits; `#`
   clears it.
3. Turn **Repeat text** on. GATE stands in the top bar.

The radio has one receiver: it changes the mode, waits for a quiet moment,
sends, and comes back. A message that arrives in these seconds is lost. Any key
brings your channel back at once; a message being sent then is cut off. The text
begins with `>` and the address of the sender; such a text is never sent on by
another radio, so gateways do not play ping-pong. The same text within ten
minutes is sent on once. Pagers take 40 characters: longer messages are cut.

## PACE plan

Where to call when a channel does not work: **P**rimary, **A**lternate,
**C**ontingency, **E**mergency. Write `/config/pace.txt`, one line each: the
letter, where, and a note.

```
P,OM0RATN,Call on the hour
A,145.500,Simplex
C,433.450 dmr,Channel 12 on the other radios
E,#12,Listen for five minutes
```

Where is the name of a channel, its number (`#12`), or a frequency in MHz with a
mode (`fm`, `dmr`, `m17`). Nothing behind it means FM.

| Key | What it does |
|---|---|
| Up, Down | choose |
| Enter | show the note; again: tune there |
| F1 | read it aloud, press again to stop. Needs the voice files |

## Lone worker

A timer for somebody who works alone. Off as delivered.

1. Choose **Ask after**: the time without a key or the PTT until the radio asks.
2. It lights up, beeps every 5 seconds and asks **Are you well?** Press any key.
3. Without an answer within **Answer in** it counts down 30 seconds on the whole
   screen, with a beep each second. Any key stops it.
4. Then the siren sounds until you press **Enter**.

**Alarm (TX)** is **Siren only** at first: nothing is sent. **DMR emergency** and
**APRS emergency** transmit, on the channel in use, and only while the radio is in
that mode. The tool tells you when the radio could not send, for example **Not in
DMR mode**. Locked keys with Lock PTT hold the alarm back, unless
**TX without PTT** is **Any screen**.

It is a help and no safety device: a radio that is off, empty or out of range
tells nobody.

## Schedules

The radio reminds you of a net, and can listen to it for you. Write
`/config/schedule.txt`, one line each: time, days, minutes, where, and a note.

```
19:00,mon-fri,30,OM0RATN,Evening net
08:30,sat sun,15,145.500,Simplex round
12:00,daily,5,,Check the batteries
```

The times are those the radio shows, so its **UTC timezone** setting counts.
"Where" is written as in the PACE plan; leave it empty for a reminder alone.

In **More tools > Settings**:

| Setting | What it does |
|---|---|
| Alarm | Off, a line on the screen, or that and a beep (default) |
| Tune on alarm | go to the channel, and back when the time is over. Off by default |

The radio goes there from the main screen after 5 seconds of silence, so a call is
never cut off. With the squelch open it does not go. While it is there the top
line says "until 19:30", and it **only listens: the PTT is off**.

| Key | What it does while it is there |
|---|---|
| Enter | stay on that channel, the PTT works again |
| Esc | go back now |
| any other | go back, then do what the key always does |

It works in standby too: leave the main screen open. The display stays dark.

**Schedules** in the menu lists them; Enter shows one, Enter again tunes there now.

## Net control

A list of who checked in to a net, up to 60 stations.

| Key | What it does |
|---|---|
| `*` | type a callsign or DMR ID: `2` is A, again B; Down for the next letter on the same key, `#` for digits and back |
| `#` | pick a station heard lately |
| Enter | next state: in, tfc (has traffic), prio (priority), left |
| 1 | the station was heard now, for FM without IDs |
| 3 | go to the next quiet station |
| 9 | take the station out |
| 0 | new net: Enter keeps the old list in a file, 9 deletes it |

The title counts who is there, and who of them has traffic or priority.

**Who went quiet:** a station not heard for 30 minutes shows "q 42m", and the
title counts them. **Settings > Quiet stations** changes the time or switches it
off. In DMR, M17 and Fusion the radio hears by itself who talks, also while this
list is closed (the [event log](standby-and-log.md#event-log) has to be on). In FM
without an ID it cannot know: press `1` when you hear somebody. Without the clock
nobody is quiet.

The list
survives switching off. It is `/nets/current.csv`; the old ones lie beside it,
named by date and time in UTC, and open in a spreadsheet.

## Profiles

The settings of the radio under a name: "home", "hike", "net". Set the radio up as
you want it, press `*` and type a name. Later choose the profile and press Enter:
the radio first shows what would change.

| Key | In the list | In the changes |
|---|---|---|
| Enter | show the changes | switch, but not the rows with `!` |
| `#` | | switch those too |
| `*` | save the present settings under a new name | |
| 0 | overwrite this profile, it asks first | |
| 9 | delete it, it asks first | |

**`!` marks what could make the radio transmit by itself, lift a limit, or let
others do more.** Nothing marked is ever switched by Enter, by a script or by a
shortcut. Passwords, the PIN and calibration are never in a profile. The VFOs and
the channel are not in it either.

A profile is a text file, `/config/profiles/hike.ini`. Delete lines from it and it
only switches what is left. See also `rtxctl.py profile`.

## Shortcuts

A digit can stand for a menu, a setting, an action of the F1 key, a script or a
profile. Press it in the main menu, or **hold it on the main screen**.

Choose the digit, Enter, the kind, then the target. In long lists `*` and `#` go
ten rows. `#` in the list of kinds takes the shortcut away.

A setting opens as a page of its own: Up and Down change it. As delivered no digit
has a shortcut, and a digit without one does what it always did. **Settings >
Shortcuts** limits them to the main menu or switches them off.

## Zone places

A zone can have a place on the map. When you come there the radio offers the zone.

1. Go there, or set a fixed position. In **Zone places** choose the zone and press
   Enter. It gets this place and a radius of 10 km.
2. `*` and `#` change the radius, `9` takes the place away.
3. Set **Settings > Zone by place** to Ask or Switch. It is Off as delivered.

| Setting | What happens on coming into the area |
|---|---|
| Ask | "Zone Town? Enter goes there" on the main screen; Esc stays |
| Switch | the radio goes to the first channel of the zone by itself, only from the memory screen and after 5 quiet seconds |

It happens once for each arrival: a zone you choose by hand stays. Where areas
overlap the smallest one counts. Your position is not transmitted by this. On the
PC: `rtxctl.py zone-place set Town 48.1486 17.1077 20`.

## Battery

Shows the voltage, the charge, the time left at the present rate, and the charge
over the last 24 hours, one step each 15 minutes. The time left appears after 20
minutes and 3 % of use. It is an estimate. The graph starts empty at each power-on.

**Battery log: On**, or Enter on this page, writes voltage and charge each minute
to `/log/battery.csv`.

## QR code

A code for the camera of a phone. Left and Right choose: the position, a link to
a map, the callsign, the DMR ID, or the channel. Nothing is transmitted.

## Audio spectrum

The tones in what the receiver gives, from 0 to 4 kHz, in FM only. The top line
is the strongest frequency and its level below full scale. Enter holds the
picture, `*` shows or hides the peaks. With the squelch closed there may be
nothing to see.

**Audio scope** shows the same audio as a wave, with a line every 4 ms. Up and
Down change the time shown, Enter holds the picture. The top line says how loud
it is: near 100 % it is clipped.

**Tone counter** gives the frequency of one tone to 0.1 Hz, new every second: a
CTCSS tone, a 1750 Hz call, a beacon. The sound filters of the radio may take a
CTCSS tone away before it gets here.
