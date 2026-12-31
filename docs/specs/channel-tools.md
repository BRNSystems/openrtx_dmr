<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Channel tools

Branch `channel-tools`, `CONFIG_CHANNEL_TOOLS`: MD-UV3x0 and the emulator. The
behaviour is our own; other firmwares were only looked at for the list of
features. **Tests and emulator only, not tried on the radio.**

## Save what is tuned as a channel

`core/channel_save.c`, `ui/default/ui_cpsedit.c`.

- MONI + Enter on a main screen, or `2` in Menu > Channels, opens the channel
  editor on a free slot, filled with what is tuned now: frequencies, mode,
  bandwidth, tones, DMR or M17 data. On a memory channel this makes a copy with
  the changes made since.
- Power: the level the radio transmits with now. The timeslot is the one in
  use, so also that of a target typed in. The target itself is not stored: a
  channel names a contact, not an ID.
- The name proposed is the receive frequency, with the mode if it is not FM
  ("145.500", "438.800 DMR"), and a number if there is such a channel already.
- With a zone in use the row **Add to zone** puts the channel at its end; it
  is On here, and Off for `1`, a new channel from the defaults.
- A full zone, or an error, leaves the channel stored and says so.
- Esc goes back to where the editor was opened.
- Host link: `HOSTLINK_CMD_SAVE_CHANNEL` (0x73), `rtxctl.py save-channel [NAME]
  [--zone]`. It answers with the number of the channel. Not for scripts, nor
  for the network services: it writes the codeplug.

## Go to a channel by its number

`core/channel_digits.c`, `ui/default/ui_channel_digits.c`. On the memory screen
digits type the number shown there, of the zone or of all channels. The name of
that channel is shown in place of the one in use, "?" if there is none.

| Setting `channel_digits` | |
|---|---|
| 2 s (default), 1 s, 4 s | goes there that long after the last digit |
| Enter | waits for Enter |
| Off | digits do nothing, as before |

Enter goes at once, Esc cancels, `#` takes a digit back. A digit after four
starts a new number. PTT, or leaving the screen, cancels. Nothing on this
screen used the digits: with the PTT held they stay DTMF, with MONI macros,
and the DMR call to an ID is typed in Menu > Tools > DMR call. A digit typed
while scanning ends the scan, as any key does, and counts.

## Find by name

`cps_find()` in `interfaces/cps_io.h`, `ui/default/ui_find.c`. `0` in Channels,
Contacts or Banks opens it. Letters are typed as in any text field; the list
shows the names that have the text in them, in any case, in the order of the
codeplug.

- Enter uses the entry as Enter in the list does, F1 edits it, Up and Down
  move, Esc takes a letter back and leaves when there is none. A long Esc
  leaves.
- It reaches every record. The lists themselves show the first 256.
- `cps_find()` looks at a number of records in one opening of the file. The UI
  thread looks at `FIND_BATCH` of them at each pass, so keys stay quick, and
  keeps the numbers of the first `FIND_MAX` matches only.
- The same call finds the first unused slot, and a contact of the same station.

## Contact with a timeslot

A DMR contact has a timeslot of its own: as the channel, 1 or 2. Used

- by Enter on the contact in the list: the call goes out, and is listened for,
  in that slot, until another target is set. MONI + 1 or a host link command
  that sets the slot takes over from it;
- by choosing the contact in the channel editor: it sets the Timeslot row too,
  which can then be changed.

A channel that names the contact keeps its own timeslot otherwise.

Stored in five bits of the contact record that were padding. Codeplugs moved to
the file system by an earlier `rtxctl` have there whatever was in the memory of
the radio, so only the two values of `SLOT_MARK_1` and `SLOT_MARK_2` count, chosen
not to be what usually lies in memory; everything else is "as the channel". In
the TYT layout the two bits above the receive tone, 0b11 as TYT writes them, are
1 or 2. Older firmware ignores all of these bits. In `contacts.csv` the column is
`timeslot`: `channel`, `1` or `2`; a file without it changes nothing.

## Last heard

Before, the keys there only moved the selection. Enter now opens the actions for
the station:

| Action | DMR | M17 | APRS |
|---|---|---|---|
| Call | private call, as typed in DMR call | sets the destination | |
| Message | yes | yes | yes |
| Call alert | yes, **transmits** | | |
| Save contact | yes | yes | |

- "Call" and "Call alert" need the channel in use in the mode of the station:
  they do not tune. "Other frequency" warns when it was heard on another one.
- "Save contact" opens the editor on the new contact, with the callsign of the
  user list as its name if it is there. If the station is a contact already, the
  editor opens on that one.
- Stations heard in other modes, and IDs heard in FM, have no action.
