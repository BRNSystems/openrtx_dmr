<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Settings profiles

## Behaviour
A profile is the settings of the radio under a name: "home", "hike", "net".
The present ones are saved as a profile, and a profile is switched to from the
radio, a script or the PC, after a look at what it would change.

**Tools > More tools > Profiles** lists them.

| Key | In the list | In the changes |
|---|---|---|
| Enter | show what the profile would change | switch, without the rows marked `!` |
| `#` | | switch, with them |
| `*` | save the present settings under a new name | |
| `0` | overwrite the profile, asked first | |
| `9` | delete it, asked first | |
| Esc | leave | back, nothing changed |

A row of the changes is the setting, its value now and the one of the profile.

## What a profile may not do silently
| Settings | In a profile |
|---|---|
| PIN, PIN after dark, network password, encryption of texts | never: not saved, refused in a file |
| Calibration and trims, debug options, counters, raw data | never |
| Display, keys, squelch, scan, dual watch, recording, receive options | switched by Enter |
| Everything else: what transmits or answers by itself, what others may do over the network | `!`, unless the change is back to the value as delivered |
| What limits transmitting or tells who transmits: TX power and timer, PTT lock, busy lockout, limits of scripts and repeating, callsign, DMR ID | `!`, always |

The list in the code names the harmless settings. A setting added later is
marked `!` until someone puts it there.

- The changes are counted and marked before anything is switched. `!` rows are
  switched only by `#` on that screen, or by the PC with `--all`.
- A script can switch a profile, never its `!` rows.
- A host link over the network cannot switch `!` rows either.
- The VFOs, the channel and the zone are not part of a profile.
- Nothing is switched while the radio transmits.

## Files
`/config/profiles/NAME.ini`, NAME of 1 to 16 letters, digits, `-` and `_`. The
format is that of [settings.ini](config-files.md) without its help texts and
the VFOs. A key left out of the file keeps its value: a profile edited down to
three lines switches three settings. A line that is not understood, out of
range or refused is skipped and logged.

The radio writes one in a thread of its own from a copy, as the settings file;
it is about 6 KB.

## Interface
Host link CONFIG (0x69):

| Op | Payload | Answer |
|---|---|---|
| 5 PROFILE_SAVE | name | |
| 6 PROFILE_LOAD | flags u8 (1: also the `!` rows), name | settings changed u16, `!` rows left out u16, lines skipped u16 |
| 7 PROFILE_DIFF | first u16, name | settings that differ u16, then their names from the first-th on, as many as fit in 480 B, a newline after each, `!` before a `!` row |

`rtxctl.py profile list`, `save NAME`, `load NAME [--all]`, `diff NAME`,
`rm NAME`. Script: `profile NAME`.
