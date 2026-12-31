<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Digit shortcuts

## Behaviour
Each digit can stand for something that is otherwise several menus away.

- **In the main menu** a digit runs its shortcut.
- **On the main screens** a digit held for the time of `long_press` runs it.
  The digit typed by the press is dropped. A digit held while a frequency or a
  channel number is already being typed is a digit, as before.
- A digit without a shortcut does what it always did.
- Not while the keys are locked, a text is typed, or PTT is pressed: with PTT
  the digits are DTMF.

| Kind | Target | What it does |
|---|---|---|
| `menu` | name of an entry of the main menu or of More tools: `Scope`, `Net control` | opens it |
| `setting` | key of a setting with a number, as in settings.ini: `theme` | a page with this setting, changed by left and right |
| `action` | name of an action of the F1 key: `Dual watch` | does it, on the main screen |
| `script` | name of a script | starts it |
| `profile` | name of a [settings profile](settings-profiles.md) | switches to it, without what it marks with `!` |

A script transmits only as far as `script_tx` allows, whatever started it.

**Tools > More tools > Shortcuts** shows the ten digits. A digit selects its
row, Enter picks the kind and then the target from a list (`*` and `#` go ten
rows up and down), and `#` in the first list clears the shortcut.

| Key | Menu | Values | Default |
|---|---|---|---|
| `shortcuts` | More tools > Settings > Shortcuts | Off, Menu, Menu and held | Menu and held |

As delivered no digit has a shortcut, so nothing changes until one is given.

## File
`/config/shortcuts.txt`, a line `digit,kind,target` for each, quoted as
[CSV](config-files.md); `#` begins a comment:

    1,menu,Scope
    2,setting,theme
    3,script,demo-morse

It is read when a shortcut is used, so a file copied to the radio works at
once, and it takes no memory. A line not understood is skipped; the first line
of a digit counts. A target that does not exist, as a deleted script, shows a
message. `rtxctl.py shortcut` lists, sets and clears them.
