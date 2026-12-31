<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Installing and updating

[Back to the guide](README.md)

You need a PC with Linux, a USB programming cable for the radio, Python 3 and,
to build the firmware, Docker. The helper scripts below were only used on
Linux.

## What to choose

| Target | Radio |
|---|---|
| `mduv3x0p` | MD-UV380/UV390 Plus, 10 W |
| `mduv3x0` | MD-UV380/UV390, 5 W |
| `mduv3x0p_mod`, `mduv3x0_mod` | the same with the OpenRTX hardware modification |

Only take a `_mod` target if the radio really was modified. The modification is
work with a soldering iron inside the radio; it is described by the OpenRTX
project.

## Before you start: allow USB access

Copy `99-openrtx.rules` from the repository to `/etc/udev/rules.d/`, then plug
the radio in again. Without it you need `sudo` to write firmware. It also makes
programs show the radio by its name, "MD-UV390 Plus" (or "MD-UV380" for the 5 W
models), instead of "STMicroelectronics Virtual COM Port".

The serial port of the running firmware needs the group that your system uses for
serial ports, mostly `dialout`, on Arch Linux `uucp`:
`sudo usermod -aG dialout $USER`, then log in again.

## Build

The build runs in the project's container, so nothing else has to be
installed:

```
scripts/build_flash_mduv3x0.sh --build-only mduv3x0p
```

The result is `build_cm4/openrtx_mduv3x0p_wrap`. To run any other command in
the container, use `scripts/devcontainer.sh COMMAND`.

## Start the radio in DFU mode

DFU is the bootloader's update mode. The bootloader is never overwritten, so a
failed update can always be repeated.

- **With keys**: switch the radio off. Hold PTT and the side key next to it
  (MONI). Switch the radio on. The screen stays dark.
- **From this firmware**: Settings > Bootloader, or `rtxctl.py dfu`. After that
  the radio waits in DFU mode until a firmware is written.

## Flash

```
scripts/build_flash_mduv3x0.sh mduv3x0p
```

This builds, writes the firmware with `radio_tool` and starts the radio again.
For the 5 W radio there is also `scripts/flash_mduv3x0_nonplus.sh` (add `--mod`
for a modified one). The scripts take these options:

| Option | Effect |
|---|---|
| `--build-only` | do not touch the radio |
| `--debug` | a build that writes debug text to the USB port |
| `--stay-in-dfu` | do not restart the radio afterwards (not in the 5 W script) |

Updating is the same step again. Settings and files stay.

## The first installation, step by step

The factory firmware uses the external flash in its own layout. This firmware
keeps files there. The change **erases the whole external flash**. It never
happens by itself: you start it, and it wants a fresh backup.

1. Flash the firmware as above.
2. Make a backup and compare it with a second reading:

   ```
   scripts/rtxctl.py backup my-backup --verify
   ```

   The directory then holds one file for each memory area and a
   `manifest.json` with checksums. **Keep a copy in another place.** It holds
   the calibration of this one radio, which nobody can give you again.
3. Convert the flash. The backup must be less than an hour old:

   ```
   scripts/rtxctl.py migrate --backup my-backup --yes
   ```

   It formats the flash and writes your channels, contacts and zones back as
   files.
4. Optional: the user list and the voice files.

   ```
   scripts/rtxctl.py userdb-import user.csv --prefix 232,262
   scripts/rtxctl.py voice
   ```

## Going back

`rtxctl.py restore` writes the external flash of a backup back:

```
scripts/rtxctl.py restore my-backup "External flash" --yes
```

This removes the file system and all files in it. The calibration area cannot
be written by this command, on purpose. To return to the factory firmware,
restore the external flash first and then flash the factory file in DFU mode
with the maker's tool. This way back was not tried with this firmware.

## If something goes wrong

- **Screen dark after an update**: start DFU mode with the keys and flash
  again.
- **The radio restarts by itself**: read the crash report with
  `scripts/rtxctl.py crash`, and see
  [Tools > Diagnostics](gps-and-tools.md#diagnostics).
- **A script makes the radio crash at power-on**: hold any key while you switch
  it on. No script starts then.
- **Forgotten PIN**: `scripts/rtxctl.py config set pin=`.
