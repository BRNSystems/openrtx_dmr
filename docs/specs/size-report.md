<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Build and Size Report

## Behaviour
A script builds the stock and mod images of the Plus 10 W and prints flash,
CCM and main-RAM use per region, the delta against a stored baseline, and the
largest symbols that grew. It fails when a region passes a set threshold
(flash 90 %, CCM 85 %).

## Interfaces
`scripts/size_report.py --build-dir build_cm4 --target openrtx_mduv3x0p
[--baseline scripts/size_baseline.json] [--update]`; reads `size -A` and the
map file. Output: a text table and an exit code.

## Hardware facts
Regions from `platform/mcu/STM32F4xx/linker_script_MDx.ld`: flash
0x0800C000, 868 352 B; CCM 64 KB (`.data`, `.bss`, main stack); main RAM
128 KB (`.bss2` then heap). Baseline values in `hardware-facts.md` 2.

## Edge cases
A target built for the wrong variant: the script prints the
`PLATFORM_MDUV3x0P` define found in `compile_commands.json` and refuses to
compare against the other variant's baseline.

## Tests
Host: parse a stored `size -A` output and map excerpt (fixtures in
`tests/`); thresholds.

## Isolation
Script only; commit: scripts.
