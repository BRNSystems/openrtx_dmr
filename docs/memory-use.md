<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Memory Use

What is left for new features. Image sizes are of `mduv3x0p` at 85b37035,
2026-12-30; heap values were read with it from an MD-UV390 Plus, by
`rtxctl.py memory`, receiving in each mode.

## MD-UV3x0 Plus, modified (`openrtx_mduv3x0p_mod`)

| Memory | Used | Size | Free | Remark |
|---|---|---|---|---|
| Flash | 798856 B | 976 KB | 200568 B (195 KB) | 2026-12-31; the settings sector (128 KB) is program space now |
| Fast RAM (`smallram`, CCM) | 62784 B | 64 KB | **2752 B** | static variables and thread stacks; DMA cannot use it |
| Main RAM (`largeram`) | 41216 B | 128 KB | 89856 B | 40 KB of it is the screen; the rest is the heap |
| Heap, FM mode | - | 89600 B | 70408 B | |
| Heap, M17 mode | - | 89600 B | 40216 B | 2 KB of it for confirmed packets |
| Heap, DMR mode | - | 89600 B | **27592 B** | the least of the three |
| Files (littlefs) | 13135872 B | 16 MB | 3641344 B (3.5 MB) | voice prompts are here, not in the flash |

The lowest free heap since the start was 25600 B, on changing to DMR. Calls,
transmitting, USB sound and recording on top of a mode were not measured.

## Other targets

| Target | Flash used | Size | Free |
|---|---|---|---|
| **RT-4D** | 251864 B | 246 KB | **40 B** |
| MD-UV3x0, not modified | 669720 B | 848 KB | about 194 KB |
| GD-77, DM-1801 | about 258400 B | 494 KB | about 241 KB |

The RT-4D is full. Code shared by all radios must cost it nothing, or its
image no longer links. New features stay behind a `CONFIG_` macro it does not
define; `scripts/build_all.sh` finds a mistake. It did not grow by the last
eight branches.

## Rules that follow

- Flash is no worry on the MD-UV3x0: most features took 2 to 15 KB.
- **No new static buffers there.** Memory on the heap, taken when a mode or
  screen opens and given back when it closes, as M17 does it.
- Room in the fast RAM can be won: the buffers of the host link
  (`hostlink.c`, 8144 B) are static. On the heap they would cost it 8 KB all
  the time, as the host link always runs.
- DMR has the least heap of the modes measured: what works beside every mode
  has about 25 KB, in one piece less.
