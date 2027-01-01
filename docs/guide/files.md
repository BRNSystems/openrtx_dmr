<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Files on the radio

[Back to the guide](README.md)

The whole 16 MB flash is one file system. Everything the radio keeps is a file:
channels, settings, messages, recordings, pictures.

## Folders

| Path | Content |
|---|---|
| `/config/settings.ini` | all settings, as text |
| `/config/channels.csv`, `contacts.csv`, `zones.csv` | the codeplug as tables |
| `/config/README.txt` | explains the columns of these tables |
| `/config/pace.txt`, `schedule.txt` | the PACE plan and the schedules, see [More tools](more-tools.md#pace-plan) |
| `/config/profiles/` | [settings profiles](more-tools.md#profiles), a file for each |
| `/config/shortcuts.txt`, `zone_places.csv` | the [digit shortcuts](more-tools.md#shortcuts) and the [places of the zones](more-tools.md#zone-places) |
| `/config/hosts.txt`, `bookmarks.txt` | addresses and bookmarks, see [Networking](networking.md) |
| `/config/terminal.txt`, `irc.txt` | what was typed last in Terminal and IRC |
| `/cps` | the codeplug the radio uses. Do not edit |
| `/msg` | message contacts, quick texts |
| `/sms/inbox` | messages |
| `/rec` | recordings |
| `/sstv` | received pictures |
| `/screens` | pictures of the screen |
| `/log` | text log, event log |
| `/gps`, `/gpx`, `/signal` | waypoints, repeaters, track, signal log |
| `/pocsag` | pager numbers and pages |
| `/ook/presets.csv` | remote control codes |
| `/m17/dest.txt` | reflectors and stations |
| `/db/users.bin` | names of DMR IDs |
| `/voice` | voice files |
| `/nets` | net control lists, as CSV |
| `/www` | your own web pages |
| `/sat/sats.txt` | elements of satellites |
| `/keys` | keys of encrypted texts, **secret** |
| `/otp/keys.txt` | keys of the one-time codes, **secret** |
| `/scripts` | scripts and their logs |
| `/inbox`, `/share` | files received, zones to send |

A folder appears when it is first needed.

## Files on the radio itself

**Menu > Files**. Enter opens a folder or shows the actions of a file, `#` shows
the actions, Esc goes up.

Actions: View, Edit, Rename, Delete, New file, New folder, Play, Send (TX) for a
recording, Send file (TX), Send files (TX) for a folder, Send to group (TX), Import zone, Zone to file. Only
those that fit the file are shown. In the viewer 1 jumps to the start and 9 to
the end.

## With a PC as a drive

**Menu > USB Files**, then open the radio in the file manager. It appears as a
portable device, as a phone does (MTP), not as a disk with a letter.

- Press **Back** on the radio when you are done. Changed settings and CSV files
  are then taken over.
- Until then `rtxctl.py` cannot reach the radio: the USB port does one thing at
  a time.
- The radio does not lose files if you just pull the cable, but a copy in
  progress is lost.

## With rtxctl.py

```
scripts/rtxctl.py ls /rec
scripts/rtxctl.py get /config/settings.ini
scripts/rtxctl.py put quick.txt /msg/quick.txt
scripts/rtxctl.py df
```

## settings.ini

Every setting is one line `key = value`. The comments above each line explain
it, and the [settings reference](settings.md) lists all keys.

- The radio writes the file about two seconds after a change.
- After you edit it through USB Files, the radio reads it when you press Back.
  If the radio is transmitting, it waits for the end and says so.
  With `rtxctl.py`:

  ```
  scripts/rtxctl.py config set scan_hang_100ms=30 callsign=N0CALL
  ```

- A line the radio does not understand is skipped. The others still count.
- The radio writes the file anew each time. **Your own comments are lost.**
- The PIN and the network password are in this file, in plain text.

## Codeplug as CSV

`channels.csv`, `contacts.csv` and `zones.csv` open in any spreadsheet program.
Save them as CSV with commas, not semicolons.

```
scripts/rtxctl.py config export
scripts/rtxctl.py get /config/channels.csv
scripts/rtxctl.py put channels.csv /config/channels.csv
scripts/rtxctl.py config import channels
```

- The first row holds the column names. `number` is needed, starting with 1. An
  empty field keeps the present value.
- **A channel or contact that is missing in the table is deleted.** Set
  `csv_merge=1` to keep it. If any line has a fault, nothing is deleted.
- Zones are never deleted.
- `timeslot` of a contact is `channel`, `1` or `2`. A table without this column
  changes nothing.
- Make a [backup](installing.md) before a large change.
- Through USB Files the import runs by itself when you press Back.

395 changed channels took about 3 seconds on the radio.

The factory programming software of the radio does not work with this
firmware.

## User list

The radio shows the callsign and first name of a DMR ID if it has a list. Get
`user.csv` from the site of your DMR ID registry, then:

```
scripts/rtxctl.py userdb-import user.csv --prefix 232,262
```

`--prefix` keeps only IDs that start with these numbers. The whole world does
not fit.
