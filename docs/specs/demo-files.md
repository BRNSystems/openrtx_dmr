<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Demo files

A radio with an empty flash shows nothing of its scripts and web pages. The demo
is a set of small files that do, made to learn from as well. The user's side is
in [the guide](../guide/demo.md). The firmware does not know of it and grows by
nothing.

## Source
- `scripts/demo/volume/`: the files, in the directories they have on the radio.
- `scripts/demo/settings.ini`: the settings the web pages need.
- `scripts/demo/make_media.py`: computes the picture and the recording. Nothing
  in the demo comes from third parties.
- `scripts/rtxctl_demo.py`: installs and removes. rtxctl.py loads it when needed.

## Rules for the files
- Names start with `demo-` in `/scripts`; pages are in `/www/demo`. At most 16
  scripts: the screen shows no more.
- Nothing transmits by itself. One script sends at all, `demo-send-tx`: after two
  different keys and ten seconds, and only as [automation.md](automation.md)
  allows it.
- Pages work on a phone, in light and dark, and load nothing from elsewhere.
- What would replace the user's own data (channels, waypoints, schedules) lies in
  `/demo` and is not used until the user copies it.
- `tests/unit/demo_scripts.cpp` compiles all scripts, and limits their code to
  1.5 KB so that they start with little memory. `scripts/test_rtxctl_demo.py`
  checks the links and looks for commands that transmit.

## Installing
`/demo/manifest.txt` has a line for each file, `SHA-256 path`, and `dir path` for
each directory the demo made.

| On the radio | demo-install | with --force |
|---|---|---|
| no such file | write | write |
| the same | nothing, note it | the same |
| as in the manifest, so of an older demo | write | write |
| anything else: the user's | keep, and say so | write |

- The free space is shown first. 256 KB have to stay free.
- The manifest is written before the files with old and new checksums, and again
  at the end. An install that was cut short can be repeated or removed.
- Each file is written under a temporary name and renamed.
- Files of an older demo that this one no longer has are removed if unchanged.

`demo-remove` puts the settings back, stops the scripts of the demo and takes them
off the start at power-on, removes the unchanged files, then the directories it
made if they are empty. Logs of the scripts stay.

## Settings
`demo-settings on` is a step of its own and says what it switches on. It
- accepts only names on a list in the tool: none that transmits;
- refuses while the radio answers by radio (`net_air`), as the pages would then go
  on the air;
- asks for a network password if there is none, or takes `OPENRTX_PASSWORD`, never
  an argument. An existing password stays. It is set first and removed last;
- refuses if `settings.ini` cannot be read: a password might look unset.

`/config/settings-demo.json` keeps for each changed setting the value before and
the value of the demo. `off`, and `demo-remove`, put the old one back only where the
demo's is still set. The file can hold the password. The network services never show
a path that starts with `/config/settings`.
