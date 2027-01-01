/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MAP_H
#define MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Offline map from a file of the volume, docs/specs/map.md.
 */

#define MAP_FILE "/gps/area.map"
#define MAP_WIDTH 160U  ///< Of the view, pixels.
#define MAP_HEIGHT 112U ///< Likewise.
#define MAP_NAMES 8U    ///< Place names shown at once.
#define MAP_NAME_SIZE 16U
#define MAP_SCALES 10U  ///< Steps of the scale.

/**
 * What a pixel of the map shows; the kinds of lines in the file too.
 */
enum mapKind {
    MAP_EMPTY = 0,
    MAP_MINOR, ///< Small road.
    MAP_MAIN,  ///< Large road.
    MAP_WATER, ///< River or shore.
    MAP_PLACE, ///< Place name, only in the file.
};

/**
 * What part of the world is shown.
 */
struct mapView {
    int32_t latitude;  ///< Of the centre, millionths of a degree.
    int32_t longitude; ///< Likewise.
    uint8_t scale;     ///< Below MAP_SCALES, 0 is the closest.
};

/**
 * A place name.
 */
struct mapName {
    int16_t x; ///< Pixels from the left.
    int16_t y; ///< Pixels from the top.
    char text[MAP_NAME_SIZE];
};

/**
 * The picture of a view.
 */
struct mapPicture {
    uint8_t pixels[(MAP_WIDTH * MAP_HEIGHT) / 4U]; ///< 2 bits each.
    struct mapName names[MAP_NAMES];
    uint8_t nameCount;
};

/**
 * Metres a pixel stands for.
 *
 * @param scale: below MAP_SCALES.
 */
uint16_t map_metres(const uint8_t scale);

/**
 * Where a place is in the view.
 *
 * @param x: pixels from the left.
 * @param y: pixels from the top.
 * @return false if it is outside.
 */
bool map_place(const struct mapView *view, const int32_t latitude,
               const int32_t longitude, int16_t *x, int16_t *y);

/**
 * Move a view.
 *
 * @param x: pixels to the right.
 * @param y: pixels down.
 */
void map_move(struct mapView *view, const int16_t x, const int16_t y);

/**
 * Draw the map of a view. The picture is empty after an error.
 *
 * @return 0, -ENOENT without the file, -EBADMSG if it is no map, or another
 * negative errno value.
 */
int map_draw(const struct mapView *view, struct mapPicture *picture);

/**
 * @return enum mapKind of a pixel.
 */
static inline uint8_t map_pixel(const struct mapPicture *picture,
                                const size_t x, const size_t y)
{
    const size_t index = (y * MAP_WIDTH) + x;

    return (picture->pixels[index / 4U] >> (2U * (index % 4U))) & 3U;
}

#ifdef __cplusplus
}
#endif

#endif // MAP_H
