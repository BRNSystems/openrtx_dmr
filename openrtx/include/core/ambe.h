/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AMBE_H
#define AMBE_H

#include "core/vocoder.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * AMBE+2 vocoder, as used by DMR: one frame carries 20 ms of speech, 160
 * samples at 8 kHz, in 72 bits (49 voice bits plus FEC).
 *
 * The implementation is platform specific: on the MD-UV3x0 it is free
 * software, lib/openambe glued by platform/drivers/audio/ambe_open.cpp.
 */

/**
 * AMBE+2 operations for the DMR codec thread. Frames are DMR_VOICE_FRAME_BYTES
 * of encoded speech, FEC included, in DMR air order.
 */
extern const struct vocoder_ops ambe_ops;

/**
 * AMBE operations of D-STAR, 3600x2400, for the same codec thread: 72 bits for
 * 20 ms, the first bit on the air in the least significant bit of a byte.
 */
extern const struct vocoder_ops ambeDstar_ops;

#ifdef ENABLE_STDIO
/**
 * Debug builds: print the encode and decode times since the last call, and
 * clear them. May block on the USB serial port: call it from a thread with
 * nothing time critical to do.
 */
void ambe_printStats(void);
#endif

#ifdef __cplusplus
}
#endif

#endif // AMBE_H
