/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CODEC2_DMR_H
#define CODEC2_DMR_H

#include "core/vocoder.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Codec2 vocoder in DMR voice frames, for DMR2: the Codec2 3200 mode used by
 * M17, whose 64 bit frame covers the same 20 ms as an AMBE+2 frame. A DMR
 * voice frame carries the eight Codec2 bytes followed by their CRC-8/I-432-1
 * (core/crc.h), which fills the 72 bits.
 *
 * The CRC tells Codec2 frames from AMBE+2 ones, and catches bit errors, which
 * DMR does not correct in voice frames: a frame failing it is played as
 * silence rather than as noise.
 */

#define CODEC2_DMR_CRC_BYTE 8 ///< Position of the CRC in the voice frame.

/**
 * Feature set ID in the link control of a DMR2 call: tells a receiver the
 * voice frames are not AMBE+2, while the call stays a standard group or
 * private voice call for repeaters and networks.
 *
 * MMDVMHost regenerates the AMBE+2 FEC of voice frames, which would destroy
 * Codec2 frames, only for FID 0x00 and 0x10, and inserts no AMBE+2 silence
 * for other FIDs (DMRSlot.cpp, https://github.com/g4klx/MMDVMHost).
 * 0x4F is not in the list of known manufacturer FIDs kept by SDRTrunk
 * (Vendor.java, https://github.com/DSheirer/sdrtrunk). It is not allocated
 * by the DMR Association.
 */
#define CODEC2_DMR_FID 0x4F

/**
 * Codec2 operations for the DMR codec thread.
 */
extern const struct vocoder_ops codec2Dmr_ops;

#ifdef __cplusplus
}
#endif

#endif // CODEC2_DMR_H
