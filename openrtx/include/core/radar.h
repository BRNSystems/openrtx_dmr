/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RADAR_H
#define RADAR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RADAR_RANGES 10U ///< Ranges of the radar view.

/**
 * A range of the radar view.
 *
 * @param index: below RADAR_RANGES.
 * @return metres from the centre to the edge.
 */
uint32_t radar_range(const size_t index);

/**
 * The smallest range that shows a distance.
 *
 * @param distance: metres.
 * @return its index, the last one if none is large enough.
 */
size_t radar_rangeFor(const uint32_t distance);

/**
 * Where something is in the radar view.
 *
 * @param distance: metres to it.
 * @param bearing: direction to it, degrees from true north.
 * @param up: direction at the top of the view, degrees from true north.
 * @param range: metres from the centre to the edge.
 * @param radius: the same in pixels.
 * @param x: pixels to the right of the centre.
 * @param y: pixels below the centre.
 * @return false if it is too far: the place is then on the edge.
 */
bool radar_place(const uint32_t distance, const uint16_t bearing,
                 const uint16_t up, const uint32_t range, const uint16_t radius,
                 int16_t *x, int16_t *y);

#ifdef __cplusplus
}
#endif

#endif // RADAR_H
