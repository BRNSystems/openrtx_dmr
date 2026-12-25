/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef APRS_DIGI_H
#define APRS_DIGI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/settings.h"
#include "protocols/data/ax25.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APRS_DIGI_DUPES 16U      ///< Frames remembered to drop duplicates.
#define APRS_DIGI_DUPE_MS 30000U ///< How long a repeated frame is remembered.
#define APRS_DIGI_MAX_N 2U       ///< Highest n of WIDEn-N repeated.

/** A frame recently repeated. */
struct aprs_digi_dupe {
    uint32_t hash; ///< Hash of destination, source and information.
    uint32_t time; ///< Tick when it was repeated, ms.
};

/** Digipeater state: the frames recently repeated. */
struct aprs_digi {
    struct aprs_digi_dupe dupes[APRS_DIGI_DUPES]; ///< Ring of recent frames.
    uint8_t next;                                 ///< Next slot to write.
    uint8_t count;                                ///< Slots used.
};

/**
 * Forget all the frames repeated.
 *
 * @param digi: the digipeater.
 */
void aprsDigi_init(struct aprs_digi *digi);

/**
 * Decide whether a received frame is repeated and rewrite its path.
 *
 * The first digipeater address not yet used decides: the own call is
 * marked used; in APRS_DIGI_FILL_IN and APRS_DIGI_WIDE mode WIDE1-1 is
 * replaced by the own call, marked used; in APRS_DIGI_WIDE mode WIDEn-N
 * with n up to APRS_DIGI_MAX_N has N decremented and the own call, used,
 * inserted before it while the path has room, or is replaced by the own
 * call when N reaches zero. Own frames, and a frame repeated within
 * APRS_DIGI_DUPE_MS, are not repeated.
 *
 * @param digi: the digipeater.
 * @param mode: digipeater mode.
 * @param own: own address.
 * @param destination: destination of the frame.
 * @param source: source of the frame.
 * @param path: path of the frame, rewritten when repeated.
 * @param information: information field of the frame.
 * @param length: length of the information field.
 * @param now: current tick, ms.
 * @return true when the frame, with the new path, is to be transmitted.
 */
bool aprsDigi_process(struct aprs_digi *digi, enum aprsDigi mode,
                      const struct ax25_address *own,
                      const struct ax25_address *destination,
                      const struct ax25_address *source, struct ax25_path *path,
                      const uint8_t *information, size_t length, uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // APRS_DIGI_H
