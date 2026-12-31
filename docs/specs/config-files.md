<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Configuration as text files

The radio keeps its settings in `/config/settings.ini`, a text file that a
person can read and change in any editor, through USB Files (MTP) or
`rtxctl.py`, without a CPS. The codeplug can be exported to and imported
from CSV files in the same folder.

## settings.ini

- Written on the first start with a file system (from an old binary settings
  file if there is one, else the defaults), and from then on by the usual
  delayed save: 2 s after a change, never while transmitting or receiving. It
  is the only place: the MD-UV3x0 has no settings sector any more.
  It is written to `settings.tmp` and renamed, so a power cut leaves the
  old file or the new one. See [Saving](#saving).
- `[section]` headers. Sections come from the start of the setting's name
  in the settings table (`core/settings_table.c`): ui, radio, fm, dmr, m17,
  ysf, nxdn, dstar, modem, scan, dual, gps, rtty, pocsag, cw, aprs, ook, sstv,
  scope, fox, log, storage, recorder. Without a matching start it is radio: so are
  mesh, standby, scripts, KISS and `file_rx`, kept there for saved files. A key is found by its name alone; the section only
  groups the lines for a reader.
- `key = value`, names of the settings table, values in its stored unit.
  Text in double quotes, `\"` and `\\` inside; byte arrays in hex.
- Comments, for a person editing without a CPS: a header explaining the
  format; above each key the menu path and label shown on the LCD, what it
  does with its unit, and for a choice every value by name (`0 = Off,
  1 = Moni+F1`); after the value its range. The texts live in
  `core/settings_help.c`. The radio rewrites the file, so comments a user
  adds are not kept.
- `[vfo_a]` and `[vfo_b]` hold the two VFOs with the fields of
  `core/channel_text.h`, the columns of `channels.csv`. VFO B is written
  once it has a frequency.
- What is written is read back without a skipped line. Fields another mode
  left in the bytes a mode uses are written as the radio treats them: a
  timeslot of 0 as 1, a tone out of its table as `off`; a frequency of 0 is
  left out, a name without its end is cut at 31 characters. (A VFO switched to
  DMR with the keys wrote `timeslot = 0`, refused when read, until
  2026-12-31.)

### Reading

- At boot and on the host link's reload. Line by line through one heap
  buffer (CONFIG_LINE_MAX 256 bytes): no tree, no second pass.
- The waypoints, contacts and OOK presets are written whole when the radio
  changes one. If the file had lines it did not understand, the file as it was
  stays beside it with `.bak` at the end of its name. Comments are not kept.
- A blank line, or one starting with `;` or `#`, is skipped. A key the
  radio does not know, a value out of range, a malformed line or a line
  longer than the buffer is skipped and logged ("settings.ini line N
  skipped"); the rest of the file still applies. A missing key keeps its
  value.
- On reload the file is read into a copy outside the state lock, the
  tuning checks run on it, and it replaces the settings under the lock.
  The UI then applies at once what the menus apply at once (backlight,
  contrast, log level, event log) and the radio is reconfigured.

### Saving

- A copy of the settings and the VFO (1 KB of heap) is written by a thread of
  its own (`core/file_job.h`, 3 KB of stack on the heap while it runs), so
  that keys, screen and radio go on. It has the priority of the host link. A
  change made meanwhile is saved after it.
- Without memory for the thread and 15 KB besides, the UI thread writes the
  file itself, as it did always before.
- When the radio transmits or PTT is pressed it stops before its next write
  and leaves the old file; closing `settings.tmp` without storing it writes
  nothing either (`fs_discard()`). At most the erase or page in progress ends
  under the transmission. It starts again once the radio neither sends nor
  receives. A signal that comes in does not stop it.
- A save that fails leaves the old file, and the settings count as not saved:
  Save Settings says "Save", the host link answers 1. It is tried again after
  the next change, when asked for (not within 10 s), and at power-off; by
  itself only if memory was missing.
- At power-off a save that runs is waited for, then the file is written
  unless this session stored exactly these settings and no file was renamed or
  removed since.
- One lock covers writing and reading the file. RELOAD waits for a save that
  runs. A PC that replaces `/config/settings.ini` with the rename command
  stops a save, and none starts for 3 s or until RELOAD, so that the file of
  the PC is not written over before it is read. Formatting and unmounting stop
  a save too.
- The file is always written whole, comments included (64 KB, 16 erased
  sectors): littlefs copies a file from the first changed byte on, so a change
  in place would save little. Nothing is written while nothing changed.

## USB Files and Save Settings

- Opening USB Files writes the settings first if they changed, notes the
  size and CRC of every configuration file (`core/config_sync.h`), and
  only then shows the files to the PC. While they are shown the radio
  writes none of them.
- Exporting, comparing and reading the files run in a thread of their own
  (`core/usb_sync.h`, 4.6 KB of heap while it runs), so the radio keeps
  working; without memory for it, in the UI thread as before. The screen says
  "Writing the files" or "Reading the files" (a box on other screens), and
  the settings are not saved until it is done.
- **While the radio transmits**, or PTT is pressed, nothing of it starts: it
  waits ("Waiting until TX ends") and is done afterwards, also when USB Files
  is opened again or the radio is switched off meanwhile.
- When USB Files ends (Back, or the PC closing the device), a file whose
  size or CRC changed is read again and applied as after RELOAD. A change
  that keeps the size and the 16-bit CRC goes unseen once in 65536.
- Settings > Save Settings starts a save of the settings and the VFO at once
  (not while transmitting). While everything in memory is already stored the
  entry is grey and its value reads "Done"; otherwise "Save".

## Host link

`HOSTLINK_CMD_CONFIG` (0x69), first byte the operation:

| Op | Name   | Answer |
|----|--------|--------|
| 0  | RELOAD | applied u16, skipped u16, first skipped line u16 |
| 3  | SAVE   | 1 while something is not in the file yet: ask again |
| 4  | SET    | nothing; takes name, NUL, value; not over the network |

The PC changes the file with the file commands (put through a temporary
name), then sends RELOAD. The binary settings and codeplug store commands
(0x70-0x74) planned before are dropped.

`rtxctl.py config`: `pull FILE`, `push FILE`, `get`, `reload`,
`set key=value ...` (or `section.key=value`, which adds the key to that
section when missing). `set` uses SET, which takes no time; what SET does not
know (the `[vfo]` keys) goes through the file.

## Codeplug as CSV

`core/codeplug_csv.h`, through the `cps_*` interface, so it works on any
codeplug store. The binary codeplug stays the store the radio uses (a
channel lookup must not parse a 3000-line file); the CSV files are an
export and an import. `/config/README.txt`, written with them, explains
every column, so the files stay plain tables.

- Fields as RFC 4180 (`core/csv.h`): a field with a comma, a quote, or a
  space at either end is quoted, a quote inside doubled.
- First row: the column names, in any order. `number` (from 1) is
  required; a column the radio does not know is ignored. A row starting
  with `#` is skipped.
- `channels.csv`: `number` and the fields of `core/channel_text.h`.
- `contacts.csv`:
  `number,name,mode,dmr_id,call_type,rx_tone,m17_address,timeslot`;
  mode `dmr` or `m17`, call_type `group`, `private` or `all`, the M17
  address as its 12 encoded hex digits. The timeslot is `channel`, `1` or `2`.
  The DMR and M17 columns apply in their mode only.
- `zones.csv`: `number,name,channels`, the channels as numbers separated
  by spaces. Up to 128 channels per zone are read.
- Export: the used records only. A file whose content (size and CRC)
  would not change is not written again, to spare the flash.
- Import: contacts, then channels, then zones. Each row starts from the
  record in the codeplug, or from the default channel for a new one; an
  empty field keeps the value. Only a record that differs is written. A
  row may append the next slot on packed stores; fixed-slot stores refuse
  numbers past their capacity. A row that does not parse, has no name, a
  number past the next slot, or that the codeplug refuses is skipped and
  logged ("channels.csv line N skipped"); the other rows still apply.
- Setting `csv_merge` ([storage]): 0 (default) mirrors, so a channel or
  contact in the codeplug with no row is deleted; 1 merges, so rows only
  add or change. Zones are never deleted. A file without its header, with
  no row applied, or with any skipped line deletes nothing. Valid rows
  still apply even when another line is invalid.
- Import updates the codeplug in place, not as a transaction. A write error
  or power loss can leave partial changes. Back up the codeplug first.
- An import writes the codeplug file once per CSV file: the records go in
  order to `/cps/table.tmp`, the new codeplug to `/cps/codeplug.tmp`, which
  is then renamed, so a power cut leaves the old one. Rows out of order cost
  one more write for each step back. 395 changed channels took 3 s on an
  MD-UV390 Plus (2026-12-31); each on its own rewrote the file: minutes.
  Meanwhile other threads cannot write the codeplug (`-EBUSY`).
- USB Files exports before it shows the files and imports the CSV files
  whose stamp changed when it ends; the shown memory channel is loaded
  again (`HOST_EVENT_CODEPLUG`).

Host link ops, added to the table above:

| Op | Name   | Argument | Answer |
|----|--------|----------|--------|
| 1  | EXPORT | -        | - |
| 2  | IMPORT | files: bit 0 contacts, 1 channels, 2 zones | applied u16, skipped u16, first skipped line u16 |
| 3  | SAVE   | -        | u8: 1 while something is not saved yet |

RELOAD, SET and IMPORT are refused (-EBUSY) while transmitting and change
nothing. `rtxctl.py` and the companion page ask again for up to a minute;
`rtxctl.py` says that it waits. `rtxctl.py config export` and
`config import [channels|contacts|zones ...]`.

## Long file work

Counted flash accesses of a host run, times worked out from typical values of
the W25Q128 (0.6 us a byte read, 1 ms a page, 50 ms a 4 KB erase), not
measured on the radio but for the save of the settings (1.06 to 1.1 s):

| Work | 50 channels | 250 | 1000 | Thread |
|---|---|---|---|---|
| Export, first time | 0.7 s | 2.6 s | 9.5 s | its own |
| Export, nothing changed | 0.2 s | 1.0 s | 3.9 s | its own |
| Import of channels.csv, one changed | 0.4 s | 1.4 s | 5.3 s | its own |
| Compare the files | 0.05 s | 0.06 s | 0.1 s | its own |
| Save the settings (64 KB file) | 1.1 s | 1.1 s | 1.1 s | its own |
| Screenshot (41 KB) | 0.7 s | 0.7 s | 0.7 s | its own |
| Codeplug editor, save one record | 0.1 s | 0.3 s | 1.0 s | UI |

**What a PTT had to wait for** while the UI thread wrote:

- The PTT of the radio: nothing. The rtx thread reads it itself, at a higher
  priority. Only what the UI decides came late: a channel or mode just chosen,
  and the end of the TX lock of a menu just left.
- The PTT of the PC: up to the whole save. The flash driver waits for the chip
  in a loop that keeps the processor busy, and the host link thread has a lower
  priority than the UI thread: it did not run at all and read the command only
  after the save. The PC counted its 2 s from sending the command, so the over
  was shorter by the wait.

So threads for files (`core/file_job.h`) have the priority of the host link,
and the driver sleeps while a sector is erased (most of the time of a write):
the host link then runs also when the UI thread itself writes.

A screenshot holds the picture on the screen while it is written; the keys
work, what they change is drawn afterwards.

Left in the UI thread: the codeplug editor and zone files, whose result decides
the next screen, and formatting; the user asks for these and waits for them.
The export at the first start runs before the threads do.

SAVE has the settings and the VFO saved without the 2 s delay; the PC asks
until it answers 0. `config set`, `get` and `pull` do so before they read the
file: it is otherwise some seconds behind, and `config set` then undid a
change of the frequency, the mode or a menu made just before (found
2026-12-30).
