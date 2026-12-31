<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Reboot into the Bootloader (DFU) from the Firmware

Requested by the user, 2026-12-23.

## Behaviour
The radio restarts into the TYT bootloader's USB DFU mode without anyone
holding PTT and side key 1 at power on, so `radio_tool` can flash it right
away. Triggers: the host link (`rtxctl.py dfu`, which then waits for the DFU
device) and Settings > Bootloader, where Enter pressed twice restarts it, the
settings saved before. The radio stays in DFU mode at
every power on until a firmware is flashed: the bootloader itself is never
touched. Refused while transmitting.

## Hardware facts
- Before starting the application, the TYT bootloader checks the first word
  of its vector table, the initial stack pointer at 0x0800C000, with
  `(SP & 0x2FFE0000) == 0x20000000`; a value that fails keeps it in DFU
  mode, as the key combination does. It reads no request from the
  application. This, and the idea of failing the check on purpose, come
  from RadioFoundry `docs/spec/hardware-dm1701.md` 15.4, which documents it
  from the DM-1701's bootloader as a proposal its firmware does not use.
  **Measured on the user's MD-UV390 Plus, 2026-12-23:** after
  `rtxctl.py dfu` the radio enumerated as 0483:df11 and stayed there until
  `radio_tool` wrote a firmware.
- Our image's initial stack pointer is 0x20000200 (`_main_stack_top`,
  `linker_script_MDx.ld`). Without bit 29 it is 0x00000200, which fails the
  check. Its top byte is at 0x0800C003; writing 0x00 there needs no erase,
  since an STM32F4 flash write can turn bits from 1 to 0 but not back
  (RM0090, embedded flash memory interface chapter, programming and erase
  operations).
- ST's ROM bootloader (system memory) is not used: on a radio at read
  protection level 1, a flash write through it first mass-erases the flash,
  the TYT bootloader included. The DM-1701 is at level 1 (RadioFoundry, same
  section); **verify on radio** for the MD-UV3x0.
- `radio_tool` writes sector 3 again with the full image, which restores the
  stack pointer word (its log erases and writes from 0x0800C000).

## Failure modes
- If the MD-UV3x0 bootloader does not check the stack pointer, it starts the
  application with a bad stack pointer, which faults at once: the screen
  stays dark. Recovery: hold PTT and side key 1 at power on, flash. The
  bootloader is never written, so this always works.
- The write fails (flash locked, error): the word reads back unchanged, the
  function returns an error and the radio keeps running.

## Interfaces
- `platform_rebootToBootloader()` in `interfaces/platform.h`, under
  `CONFIG_BOOTLOADER_ENTRY` (MD-UV3x0 `hwconfig.h`): returns only on
  failure, with a negative errno value. It refuses when the vector table is
  not at 0x0800C000 (`SCB->VTOR`), e.g. an image loaded by a debugger.
- Host link command `BOOTLOADER`: answered first, then the radio reboots.
- `rtxctl.py dfu`: sends it and waits up to 10 s for USB 0483:df11.
- Menu: Settings > Bootloader, Enter twice; `ui_flushSettings()` saves the
  settings and restarts, not while transmitting.

## Tests
- Host: the command is refused on the Linux target (ENOTSUP).
- Radio (approval): `rtxctl.py dfu`, `radio_tool -l` lists the radio, flash,
  the radio starts normally; power cycle in between to check it stays in
  DFU.

## Isolation
`CONFIG_BOOTLOADER_ENTRY`; MD-UV3x0 `platform.c`; commits: platform, core
(host link), scripts, ui, docs.
