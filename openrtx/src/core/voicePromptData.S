/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#if !defined(VP_USE_FILESYSTEM) && !defined(CONFIG_VP_NO_IMAGE)
.section .note.GNU-stack,""
.section .rodata

.global _vpdata_start
.global _vpdata_end

_vpdata_start:
    .incbin "../voiceprompts.vpc"

.set _vpdata_end, .
#endif
