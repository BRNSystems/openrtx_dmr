<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Clean-room review: M1 and follow-ups

Reviewed 2026-12-23 in a separate session, on `mduv3x0p-features` at
`6de2c449`, everything after `8bbe6387` (24 commits): host link NVM access
(`hostlink_nvm.c`), the memory report, `rtxctl.py` backup/restore/dfu/crash,
`size_report.py`, DFU entry (`platform_rebootToBootloader`), the crash log
(`crash_log.c`, the Miosix `logging.h` hook, the `portability.cpp` overflow
report, `.noinit`) and the UI stack fix.

References, read as data only (nothing run or built):

| Repository | Commit | Licence |
|---|---|---|
| RadioFoundry | `4f755642d91d6ce9cf4d50364f56fa4e21633812` | MIT (`LICENSE`; vendored code under `LICENSES/`) |
| OpenGD77-TA8BMO | `90a394e7e5cea5fc783caeeeece0f0fb74c75a01` | OpenGD77 licence (`opengd77/license.txt`): BSD-3-Clause plus clause 4, no commercial use |

Severity: **must rewrite** (copied or ported), **should reword** (close
paraphrase or a missing citation), **fine** (independent, or a shared public
source).

## Summary

No code was copied, ported or translated from either reference. No finding is
*must rewrite*. The one idea taken from a reference, the DFU entry by
clearing bit 29 of the initial stack pointer, comes from RadioFoundry's
*documentation* (where it is proposed and marked "not implemented"), is cited
in the code and the spec, and is implemented differently (a one-byte program,
an own VTOR guard). The remaining findings are documentation: stale
"unverified" marks, two uncited values, one spec claim generalised beyond its
source, and the crash log having no spec.

## Findings

### 1. DFU entry comment and spec follow RadioFoundry's prose order (should reword, minor)

- Ours: `platform/targets/MD-UV3x0/platform.c:86-93`,
  `docs/specs/dfu-entry.md:20-23`.
- Reference: RadioFoundry `docs/spec/hardware-dm1701.md:1803-1822` (15.4,
  "Route 2").
- Similar: our "takes no software flag (RAM word, backup register or reset
  cause)" lists the same three candidates in the same order as the
  reference's "It reads no RAM word, no RTC backup register or backup SRAM,
  and no reset-cause flag"; "programming flash only clears bits, needs no
  erase" mirrors its parenthesis. The design (clear bit 29 so the check
  fails until the next full write) is the reference's proposed Route 2.
- Not similar: the reference has no implementation of it (its firmware uses
  an RTC backup register and ST's ROM loader, `platform/stm32f4/sysboot.c`,
  nothing shared with ours). Our one-byte write at 0x0800C003, the VTOR
  check, the read-back and the error return are ours.
- Direction: keep the citation; state the facts in our own order and words
  (what the bootloader checks, then what we change and why), and say
  explicitly that the method is RadioFoundry's documented proposal, so the
  attribution covers the idea as well as the facts.

### 2. DFU entry verified on the radio, docs still say unverified (should reword)

- Ours: `platform/targets/MD-UV3x0/platform.c:92-93`,
  `docs/specs/dfu-entry.md:25-26`, `docs/hardware-facts.md:92` (status
  "unverified on the MD-UV3x0") and `docs/hardware-facts.md:127-128` (open
  item 8).
- Source of the change: `MDUV380_PROGRESS.md:30-31` ("DFU entry works on the
  radio", commit `576b9988`).
- Direction: record the radio test (date, image, `rtxctl.py dfu` gave
  0483:df11, stayed in DFU over a power cycle) as our own measurement, change
  the status to "ours", close open item 8, and update the code comment.

### 3. Read protection generalised to all TYT radios (should reword)

- Ours: `docs/specs/dfu-entry.md:31-34` ("TYT radios are at read protection
  level 1").
- Reference: RadioFoundry `hardware-dm1701.md` 15.4 measured one DM-1701.
- `docs/hardware-facts.md:93` already marks it "assumed for the MD-UV3x0";
  the spec does not.
- Direction: say "measured on one DM-1701; assumed, verify on radio" in the
  spec too (reading `FLASH_OPTCR` over the host link would settle it).

### 4. W25Q sector erase time has no source (should reword)

- Ours: `scripts/rtxctl.py:946`, `MDUV380_HOSTLINK.md:515` ("up to 0.4 s for
  a 4 kB sector").
- Not from a reference (no match found); it is a datasheet value, uncited.
- Direction: cite the Winbond W25Q128 datasheet's AC table (sector erase
  time, maximum) with its revision and link, and note which part the radio
  carries.

### 5. "Programming flash only clears bits" uncited (should reword, minor)

- Ours: `docs/specs/dfu-entry.md:28-30`, `platform.c:89-90`.
- Direction: cite RM0090's embedded flash chapter (programming and erase
  sections) for the bit behaviour and the byte-wide programming used.

### 6. Exception frame offsets (fine; add a citation)

- Ours: `lib/miosix-kernel/miosix/arch/cortexM4F/portability.cpp:169-170`
  (`sp[6]` pc, `sp[5]` lr).
- Reference: RadioFoundry `platform/stm32f4/crash_stm32.c:81,144,182` uses the same
  offsets, as every Cortex-M fault handler does: they are the architecture's
  stacked frame layout.
- `IRQlogHex` (`portability.cpp:141`) follows Miosix's own
  `printUnsignedInt` (`arch/common/core/interrupts_cortexMx.cpp:46`), which
  is allowed (Miosix is our base).
- Direction: cite the ARMv7-M Architecture Reference Manual (exception entry
  stack frame) in the comment.

### 7. Crash log naming close to RadioFoundry's (fine)

- Ours: `platform/targets/MD-UV3x0/hwconfig.h:96` `CONFIG_CRASH_LOG`;
  `platform/mcu/STM32F4xx/drivers/crash_log.c:13` magic "CRAS".
- Reference: RadioFoundry `hal/hal_crash.h` (`CONFIG_CRASH_LOG`,
  `CRASH_MAGIC` "CRSH"), `platform/stm32f4/crash_stm32.c:102-118`
  (`RCC->CSR` then `RMVF`).
- Similar: the macro name and the idea of an ASCII magic. Reading `RCC_CSR`
  and clearing it with `RMVF` is the RM0090 procedure, cited in ours
  (`crash_log.c:23`).
- Different: the reference keeps a 256-byte binary record (registers, task
  snapshot, CRC) in backup SRAM; ours keeps the kernel's error text in CCM
  `.noinit`, fed by a Miosix hook, and lists every reset flag from a mask
  table, not a priority cascade. Structure, names and layout are unrelated.
- Direction: none needed. `CONFIG_CRASH_LOG` is the obvious name under the
  project's `CONFIG_` rule; optionally pick a magic not spelling a variant
  of "CRASH" to avoid even the look of it.

### 8. Crash log has no spec (process)

- Ours: `crash_log.c`, `logging.h`, `portability.cpp` hook; no
  `docs/specs/crash-log.md`, and `docs/specs/README.md` does not list it.
- The clean-room rule is spec first. RadioFoundry has
  `docs/spec/crash-log.md`; ours must not be derived from it.
- Direction: write a short spec in our own words after the fact (behaviour,
  `.noinit` in CCM, the reset flags from RM0090 7.3.21, the radio result
  "the CCM record and RCC_CSR survive the TYT bootloader",
  `MDUV380_PROGRESS.md:28-29`), without consulting the reference's spec.

### 9. Spec claims a menu entry that is not implemented (fine for clean room)

- Ours: `docs/specs/dfu-entry.md:53-54` (Settings → Radio → "Update
  firmware"). No UI change for it is in this range.
- Direction: mark it as planned, or implement it.

### Checked and found independent (fine)

| Ours | Compared with | Result |
|---|---|---|
| `openrtx/src/core/hostlink_nvm.c`, host link NVM commands 0x30-0x33 | RadioFoundry `core/debuglink/debuglink_proto.h` (`READ_MEM`, `STORAGE`); OpenGD77 `application/source/usb/usb_com.c` (`cpsHandleReadCommand`/`WriteCommand`, ASCII 'R'/'W') | Different protocols and structure; ours is a thin layer over OpenRTX's `nvmem` table |
| `scripts/rtxctl.py` backup/restore (manifest, SHA-256, skip matching units, read back) | RadioFoundry `tools/backup_codeplug.py`, `cps_client.py`, `md380_migrate.py` | No shared logic, names or layout; SHA-256 of an image is generic |
| `rtxctl.py dfu` (sysfs wait for 0483:df11) | RadioFoundry `tools/stm32_dfu.py`, OpenGD77 `tools/opengd77_stm32_firmware_loader.py` | 0483:df11 is ST's DFU ID, read with `radio_tool -l` on the radio; no shared code |
| `scripts/size_report.py`, `size_baseline.json` | RadioFoundry `tools/` (no size report; ELF only detected in `stm32_dfu.py`, `serial_loader.py`) | No counterpart |
| `crash_log.c` reset-flag table | RadioFoundry `core/crash/crash.c:137` names table, `crash_stm32.c` cascade | Different form and strings |
| `platform_rebootToBootloader` | OpenGD77 `batteryAndPowerManagement.c:582` (reset on SK1+PTT), `STM32F405VGTX_FLASH.ld:44-66` | Unrelated |
| `putLe16`/`getLe32` in `core/utils.h`, `ui_main.c` and `threads.c` stack fix, `nvmem_MDx.c` areas | Both references | Generic or OpenRTX-only; no match |
| `logging.h` `WITH_ERRLOG_HOOK` | Vendored Miosix | Miosix style, as allowed |

## Citation check of the new docs

- `docs/specs/dfu-entry.md`: every hardware fact cites RadioFoundry 15.4, the
  linker script or the `radio_tool` log. Gaps: findings 2, 3, 5.
- `docs/hardware-facts.md` 5a: all four rows cite a source and carry a
  status. Gap: finding 2 (row 2 and open item 8 are stale).
- `MDUV380_HOSTLINK.md` (2.11, 2.12, command table): the `nvm` listing is
  marked "expected, not yet run"; the size table is our tool's output.
  Gap: finding 4.
- No value in this range comes only from reference *code*; the reference
  values used come from RadioFoundry `docs/spec`, which the project rules
  allow, and are marked by status.
