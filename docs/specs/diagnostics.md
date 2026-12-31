<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Diagnostics: Crash Log and Stack Report

Added 2026-12-23 to find the restart of the MD-UV390 Plus about once a
minute (a UI thread stack overflow, `MDUV380_PROGRESS.md`). Written after the
code; the clean-room review (`docs/reviews/m1-clean-room.md` on branch
`m1-clean-room-review`, finding 8) asked for it.

## Crash log

### Behaviour
When the kernel stops on an error (a fault, a stack overflow, out of
memory), the text it prints is kept, and so is the cause of the reset that
follows. After the next start `rtxctl.py crash` prints both:

```
reset: pin software
stack 0x2000bcc0 sp 0x2000bf10 pc 0x080231e8 lr 0x080238a3
***Stack overflow
```

"no error recorded" after a normal power on.

### Design
- Miosix sends every error through `IRQerrorLog()` before it calls
  `IRQsystemReboot()`. With `WITH_ERRLOG_HOOK` (our addition to
  `kernel/logging.h`) it calls `IRQerrorLogHook()` of the board instead of
  a console.
- The hook (`platform/mcu/STM32F4xx/drivers/crash_log.c`) appends the text
  to a record in a `.noinit` section of the CCM (`linker_script_MDx.ld`): the
  startup code clears `.bss` but not this, and the CCM is not used by the
  DMA or, as measured on the radio, cleared by the TYT bootloader.
- The record has a magic word and a length. `crashLog_init()`, first thing
  in `platform_init()`, moves a valid record aside, clears it, and reads the
  reset flags of `RCC_CSR`, then clears them with `RMVF` (RM0090, RCC clock
  control and status register).
- On a stack overflow the Cortex-M4F port first logs the thread's stack
  bottom, its stack pointer, and the pc and lr of the exception frame the
  processor stacked there (`arch/cortexM4F/portability.cpp`; frame layout:
  ARMv7-M Architecture Reference Manual, B1.5.6 "Exception entry
  behavior": r0-r3, r12, lr, pc, xPSR from the stack pointer up).
- Map pc and lr with `arm-miosix-eabi-addr2line -f -e <elf>` on the ELF of
  the image that crashed.

### Interfaces
`platform_crashReport()` (`interfaces/platform.h`, `CONFIG_CRASH_LOG`);
host link `CRASH_REPORT` 0x0A; `rtxctl.py crash`.

### Cost
248 B of CCM, about 0.5 KB of flash.

## Stack report

### Behaviour
`rtxctl.py stacks` lists each thread the radio has started, with its stack
size, the most it has used since it started, and what is left. A finished
thread that snapshots its stack reports use up to the snapshot, not its
final return.

### Design
- Miosix fills a new stack with a known word (`STACK_FILL`); used stack no
  longer holds it.
- Each thread calls `memprof_registerThread(name)` once when it starts
  (`core/memory_profiling.h`), which records its stack bottom and size in a
  table of 16. A thread started again under the same name replaces its entry;
  a new name is omitted when the table is full.
- Registered threads call `memprof_finishThread()` before returning,
  preserving their last-run measurement without retaining a stack pointer.
  The main thread does so after the shutdown sequence. Abnormal termination
  that bypasses this call cannot preserve the snapshot.
- The host link thread scans each live stack from its bottom for the fill word
  on request, and subtracts the context the kernel can save on a stack
  (`CTXSAVE_ON_STACK`), as Miosix's own `getAbsoluteFreeStack()` does.

### Interfaces
Host link `STACKS` 0x0B: per thread name (8 bytes, null padded), size u32,
lowest free u32. Empty on Linux.

### Static estimate
Before measuring, build with `-fstack-usage` and walk the call graph
(`MDUV380_PROGRESS.md`, "Stack analysis"); calls through function pointers
and virtual methods are not seen.

## Isolation
Kernel hook and crash log: `WITH_ERRLOG_HOOK`, `CONFIG_CRASH_LOG`, MD-UV3x0
only. Stack report: no flag, a 16-entry table (256 B on 32-bit targets),
plus registration and a final snapshot per thread.

## Page on the radio

Menu > Tools > Diagnostics (`ui_diag.c`), the same values without a PC: time
since the start, free heap now and at its lowest, space of the file volume, the
cause of the last reset with the text of the last crash, and the lowest free
stack of each thread. Up and down scroll, Enter reads the values again, Esc
leaves. The values and the text are on the heap while the page is open, about
2 KB, which the free heap shown leaves out.

## Deepest path without running it

`scripts/stack_depth.py ELF hostlinkThread` adds up the stack frames of an
image along its direct calls. It showed in 2026-12 that the compiler had put
every command handler into the frame of `hostlinkThread()`, 1496 bytes below
each command: 4436 of 4108 bytes at worst. Handlers with large locals are not
inlined any more: 2636 bytes at worst, 2256 used in fact after file transfers
and an import of 395 channels.
