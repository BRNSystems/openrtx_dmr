<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# For developers

[Back to the guide](README.md)

This page is for people who change the firmware. Read
[AGENTS.md](../../AGENTS.md) first: it has the rules for style, layers, saved data
and commits. The [specs](../specs/README.md) explain each feature.

## Where things are

| Place | Content |
|---|---|
| `openrtx/src/core/` | everything without hardware: settings, files, scan, recorder, host link, scripts, network |
| `openrtx/src/protocols/` | formats on the air: `M17/`, `YSF/`, `NXDN/`, `DSTAR/`, `P25/`, `SSTV/`, `data/` |
| `openrtx/src/rtx/` | `OpMode_*.cpp`, one handler for each mode, run by the rtx thread |
| `openrtx/src/ui/default/` | screens. `ui.c` is the state machine and the menus, `ui_menu.c` draws them, each larger feature has its own file |
| `platform/targets/MD-UV3x0/hwconfig.h` | which features this radio has: the `CONFIG_` macros |
| `platform/drivers/baseband/` | radio chips: `radio_UV3x0.cpp`, `dmr_UV3x0.cpp` |
| `scripts/` | PC tools, build helpers, their tests |
| `tests/unit/` | Catch2 tests |

## Threads of the additions

```
UI thread       keys, screens, scan, dual watch
   | rtx configuration
rtx thread      the OpMode of the mode in use; must never wait
   | frames, records in queues
recorder, log   write to the flash
host link       commands of USB serial and UDP, scripts; lowest priority
```

- The host link has one command table for the PC (`hostlink_run()` in
  `core/hostlink.c`). USB serial, UDP in USB Network and scripts all end there.
  Scripts pass a gate first, `core/script_guard.c`, which refuses every command it
  does not know.
- Received air packets never reach the host link.
- Whoever wants to stop transmissions sets `txDisable`. Nobody clears it for
  somebody else.

## Memory

[memory-use.md](../memory-use.md) has the numbers. Flash is not a problem. The fast
RAM for static variables has about 10 KB left: take memory from the heap when a
screen or mode opens and give it back when it closes. DMR leaves about 27 KB of heap.

## Build and test

All builds run in the container. `scripts/build_all.sh` builds every target and
runs all tests:

```
scripts/devcontainer.sh scripts/build_all.sh "$PWD" all
```

One target, or the emulator:

```
scripts/devcontainer.sh sh -c "cd '$PWD' && meson setup build_linux"
scripts/devcontainer.sh sh -c "cd '$PWD' && meson compile -C build_linux openrtx_linux"
scripts/devcontainer.sh sh -c "cd '$PWD' && meson test -C build_linux"
```

The emulator `openrtx_linux` has the same host link. `rtxctl.py` finds it at
`/tmp/openrtx_hostlink`. `scripts/emu_run.sh` starts it for tests.

The RT-4D is built from the same code and has no flash left. A new feature goes
behind a `CONFIG_` macro that this radio does not define.

## Add a setting

1. `openrtx/include/core/settings.h`: add the field at the **end** of `settings_t`.
   Never in the middle, that destroys saved settings.
2. `openrtx/src/core/settings_default.c`: its default.
3. `openrtx/include/core/settings_table.h`: an id at the end, before
   `SETTING_COUNT`.
4. `openrtx/src/core/settings_table.c`: the row in `table` (name and range) and the
   one in `fields`: `BITS(name)` for a bit field, `AT(name)` for another number,
   `DATA(name)` for a text.
5. `openrtx/src/core/settings_help.c`: menu path, help text, names of the choices. The
   build packs them (`scripts/help_pack.py`); code gets them with `settings_help()`.
   The last part of the path must equal the label on the screen, or `#` finds no
   help.
6. The menu. Many pages are only a list of ids drawn by `ui_settings_list.c`, for
   example `ui_securitySettings` in `ui_security.c`. Others are in `ui.c` and
   `ui_menu.c`.
7. `tests/unit/settings_table.cpp`: the name at the end of `NAMES`.
8. If scripts may change it: the list in `core/script_guard.c`. Never for
   settings that can make the radio transmit.
9. Write the reference page again and check it:

   ```
   python3 scripts/settings_doc.py
   python3 scripts/settings_doc.py --check
   ```

   If the setting is in no menu, `settings_doc.py` has a table for the reason.

A new word in a help text also needs a clip for reading aloud;
`scripts/test_vpc_tool.py` tells you which.

## Add a host link command

1. `openrtx/include/core/hostlink.h`: a number and a comment with the payload. A
   feature with several operations takes one number and an own header, as
   `hostlink_shift.h`.
2. The function in its own file, for example `core/hostlink_shift.c`, and the
   `case` in `core/hostlink.c`. Check the length and the values: they come from
   outside.
3. `core/script_guard.c`: allowed, transmits, or refused. Without an entry it is
   refused. If scripts get a word for it: `core/script_cmd.c`.
4. `scripts/rtxctl.py`: the number, a `cmd_` function, the arguments. The test is
   `scripts/test_rtxctl.py`.

## Add a mode

1. `openrtx/include/rtx/rtx.h`: a number in `enum opmode`. The numbers are stored in
   channels, so only append.
2. `openrtx/include/rtx/` and `openrtx/src/rtx/`: a class `OpMode_X` with `enable()`,
   `disable()` and `update()`. `update()` does one thing and returns. Take buffers
   in `enable()`, free them in `disable()`.
3. `openrtx/src/rtx/rtx.cpp`: the object and its `case`.
4. The format on the air goes to `openrtx/src/protocols/`, without hardware, so that
   a unit test can run it.
5. `radio_setOpmode()` of the driver, `radio_UV3x0.cpp`.
6. The UI: the list of modes in `ui.c`, the line on the main screen in
   `ui_main.c`, the name for speech in `voicePromptUtils.c`.
7. The name in `core/channel_text.c` (CSV), `core/script_cmd.c` (scripts) and
   `MODES` in `rtxctl.py`.
8. `meson.build` and a `CONFIG_` macro.

## Add a test

1. `tests/unit/NAME.cpp` with Catch2 `TEST_CASE`.
2. In `meson.build` an `executable()` with `unit_test_src` and `unit_test_opts`, and a
   `test()` line at the end of the file. The options bring the whole core, compiled
   once. A test that needs it compiled in another way lists its sources itself and
   takes `own_test_opts`.
3. Run one: `meson test -C build_linux "Settings Table Test"`. The names are those of
   the `test()` lines.

On the air, `scripts/sdr_test.py` works with a software radio. Transmit only where
you may.

## Test signals

`scripts/gen_signals.py` writes the signals that the radio can only receive as
WAV files, made from their published descriptions and not from the firmware. It
prints the command that sends the file with an SDR:

```
python3 scripts/gen_signals.py dsc --out /tmp/dsc.wav
python3 scripts/sdr_test.py fm-tx --freq 433.5 --deviation 4200 /tmp/dsc.wav
```

The script itself cannot transmit, and `sdr_test.py` refuses all but the ISM
bands. **Never send these signals on their real frequencies.** On marine channel
70 (156.525 MHz) and at 406 MHz they are a false distress alarm: a rescue starts,
and it is a crime. The numbers in the files are ones that nobody has. Keep them so.

## This guide

- `settings.md` is made by `scripts/settings_doc.py`. Do not edit it.
- All other pages are written by hand. When you change a key, a menu or a command,
  change the page too.
- What a page says about tests must come from a real test.
