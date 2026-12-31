/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DFM_H
#define DFM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "protocols/data/sonde.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Frames of the DFM radiosondes, docs/specs/radiosonde.md.
 */

#define DFM_FRAME_BITS 264U ///< Bits after the header.
#define DFM_FRAME_BYTES 33U ///< The same in bytes.
#define DFM_HEADER 0x45CFU  ///< The header, 16 bits.
#define DFM_FIXES 2U        ///< Data blocks in a frame.

/**
 * One frame without its code.
 */
struct dfmFrame {
    uint64_t fixes[DFM_FIXES]; ///< Data blocks, 13 nibbles, the last one
                               ///< tells what they are.
    uint32_t sensor;           ///< Sensor block, 7 nibbles, the first one is
                               ///< its channel.
    uint8_t errors;            ///< Wrong bits corrected.
    bool sensorValid;          ///< The sensor block could be read.
    bool fixValid[DFM_FIXES];  ///< The data blocks could be read.
};

/**
 * What the frames of a sonde have told so far. All zeros to start.
 */
struct dfmTracker {
    struct sondeData data; ///< The report being filled.
    uint32_t serial;       ///< Its number, or the part known.
    uint8_t highest;       ///< Highest channel heard: it has the number.
    uint8_t parts;         ///< Parts of the number known, a bit each.
    uint8_t blocks;        ///< Blocks of the report there, a bit each.
    uint8_t reports;       ///< Reports held back for want of a number.
};

/**
 * Read a frame.
 *
 * @param bits: the bits after the header, DFM_FRAME_BYTES.
 * @param frame: filled with its blocks.
 * @return 0, -EBADMSG for one with so many errors that it is none.
 */
int dfm_decode(const uint8_t *bits, struct dfmFrame *frame);

/**
 * Add a frame to what is known of the sonde. A position comes in parts over
 * three to five frames, the serial number over some seconds.
 *
 * @param tracker: the sonde.
 * @param frame: the frame.
 * @param data: filled with a report when one is complete.
 * @return true if it was.
 */
bool dfm_track(struct dfmTracker *tracker, const struct dfmFrame *frame,
               struct sondeData *data);

#ifdef __cplusplus
}
#endif

#endif // DFM_H
