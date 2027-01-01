/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/map.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "core/fs.h"

#define MAP_VERSION 1U
#define LEVELS_MAX 4U
#define CELL_MAX 10000000U ///< Largest cell, millionths of a degree.
#define CELLS_ACROSS 5U    ///< Of a level that is fine enough.
#define CELLS_READ 100U    ///< Cells read for a view, at most.
#define CHUNK_SIZE 128U
#define COORD_MAX 255.0f   ///< Far edge of a cell.
#define PIXEL_FAR 8000.0f  ///< Further out a place is not followed.
#define METRES_PER_MICRODEGREE 0.111195f
#define RAD_PER_MICRODEGREE 1.7453293e-8f
#define LATITUDE_MAX 85000000
#define LONGITUDE_HALF 180000000

/**
 * Start of the file.
 */
struct mapHeader {
    char magic[4];
    uint8_t version;
    uint8_t levels;
    uint16_t reserved;
};

/**
 * A level as in the file.
 */
struct mapLevel {
    int32_t south;
    int32_t west;
    uint32_t height; ///< Of a cell.
    uint32_t width;
    uint16_t rows;
    uint16_t columns;
    uint32_t index;
};

/**
 * Microdegrees to pixels.
 */
struct projection {
    int32_t latitude;
    int32_t longitude;
    float perLatitude;  ///< Pixels of a millionth of a degree.
    float perLongitude; ///< Likewise.
};

/**
 * A piece of the file.
 */
struct reader {
    struct fsFile *file;
    uint32_t left; ///< Bytes still to read from the file.
    uint8_t at;
    uint8_t filled;
    uint8_t data[CHUNK_SIZE];
};

/**
 * A cell being drawn: its south west corner and its size, in pixels.
 */
struct cell {
    float x;
    float y;
    float width;
    float height;
};

uint16_t map_metres(const uint8_t scale)
{
    static const uint16_t metres[MAP_SCALES] = { 2,   5,   10,  20,   50,
                                                 100, 200, 500, 1000, 2000 };

    return metres[scale % MAP_SCALES];
}

static void setUp(struct projection *p, const struct mapView *view)
{
    const float perPixel = map_metres(view->scale);

    p->latitude = view->latitude;
    p->longitude = view->longitude;
    p->perLatitude = METRES_PER_MICRODEGREE / perPixel;
    p->perLongitude = p->perLatitude
                    * cosf((float)view->latitude * RAD_PER_MICRODEGREE);
}

static float toX(const struct projection *p, const int32_t longitude)
{
    return ((float)(MAP_WIDTH / 2U))
         + ((float)(longitude - p->longitude) * p->perLongitude);
}

static float toY(const struct projection *p, const int32_t latitude)
{
    return ((float)(MAP_HEIGHT / 2U))
         - ((float)(latitude - p->latitude) * p->perLatitude);
}

static int16_t toPixel(const float value)
{
    if (value > PIXEL_FAR)
        return (int16_t)PIXEL_FAR;
    if (value < -PIXEL_FAR)
        return (int16_t)-PIXEL_FAR;

    return (int16_t)floorf(value);
}

static bool isInside(const int16_t x, const int16_t y)
{
    return (x >= 0) && (x < (int16_t)MAP_WIDTH) && (y >= 0)
        && (y < (int16_t)MAP_HEIGHT);
}

bool map_place(const struct mapView *view, const int32_t latitude,
               const int32_t longitude, int16_t *x, int16_t *y)
{
    struct projection p;

    setUp(&p, view);
    *x = toPixel(toX(&p, longitude));
    *y = toPixel(toY(&p, latitude));
    return isInside(*x, *y);
}

void map_move(struct mapView *view, const int16_t x, const int16_t y)
{
    struct projection p;

    setUp(&p, view);
    view->longitude += (int32_t)((float)x / p.perLongitude);
    view->latitude -= (int32_t)((float)y / p.perLatitude);
    if (view->longitude > LONGITUDE_HALF)
        view->longitude -= 2 * LONGITUDE_HALF;
    if (view->longitude < -LONGITUDE_HALF)
        view->longitude += 2 * LONGITUDE_HALF;
    if (view->latitude > LATITUDE_MAX)
        view->latitude = LATITUDE_MAX;
    if (view->latitude < -LATITUDE_MAX)
        view->latitude = -LATITUDE_MAX;
}

/*
 * Set a pixel, unless something more important is there.
 */
static void setPixel(struct mapPicture *picture, const int16_t x,
                     const int16_t y, const uint8_t kind)
{
    if (!isInside(x, y))
        return;

    const size_t index = ((size_t)y * MAP_WIDTH) + (size_t)x;
    const uint8_t shift = (uint8_t)(2U * (index % 4U));
    uint8_t *byte = &picture->pixels[index / 4U];
    const uint8_t there = (*byte >> shift) & 3U;
    if ((there == MAP_MAIN) || ((there == MAP_WATER) && (kind == MAP_MINOR)))
        return;

    *byte = (uint8_t)((*byte & ~(3U << shift)) | (kind << shift));
}

static void drawLine(struct mapPicture *picture, int16_t x, int16_t y,
                     const int16_t toX, const int16_t toY, const uint8_t kind)
{
    if (((x < 0) && (toX < 0)) || ((y < 0) && (toY < 0))
        || ((x >= (int16_t)MAP_WIDTH) && (toX >= (int16_t)MAP_WIDTH))
        || ((y >= (int16_t)MAP_HEIGHT) && (toY >= (int16_t)MAP_HEIGHT)))
        return;

    const int32_t width = abs(toX - x);
    const int32_t height = abs(toY - y);
    const int16_t stepX = (toX > x) ? 1 : -1;
    const int16_t stepY = (toY > y) ? 1 : -1;
    int32_t error = width - height;

    setPixel(picture, x, y, kind);
    while ((x != toX) || (y != toY)) {
        const int32_t twice = 2 * error;
        if (twice >= -height) {
            error -= height;
            x += stepX;
        }
        if (twice <= width) {
            error += width;
            y += stepY;
        }
        setPixel(picture, x, y, kind);
    }
}

/*
 * The next byte of a cell, or a negative value at its end.
 */
static int nextByte(struct reader *r)
{
    if (r->at >= r->filled) {
        const size_t want = (r->left < CHUNK_SIZE) ? r->left : CHUNK_SIZE;
        const int got = (want > 0U) ? fs_read(r->file, r->data, want) : 0;
        if (got <= 0)
            return -ENODATA;
        r->left -= (uint32_t)got;
        r->filled = (uint8_t)got;
        r->at = 0;
    }

    return r->data[r->at++];
}

/*
 * A point of a cell in pixels.
 */
static bool readPoint(struct reader *r, const struct cell *cell, int16_t *x,
                      int16_t *y)
{
    const int right = nextByte(r);
    const int up = nextByte(r);
    if ((right < 0) || (up < 0))
        return false;

    *x = toPixel(cell->x + (cell->width * ((float)right / COORD_MAX)));
    *y = toPixel(cell->y - (cell->height * ((float)up / COORD_MAX)));
    return true;
}

static bool readLine(struct reader *r, const struct cell *cell,
                     const uint8_t kind, const int points,
                     struct mapPicture *picture)
{
    int16_t x = 0;
    int16_t y = 0;

    for (int i = 0; i < points; i++) {
        const int16_t fromX = x;
        const int16_t fromY = y;
        if (!readPoint(r, cell, &x, &y))
            return false;
        if (i > 0)
            drawLine(picture, fromX, fromY, x, y, kind);
    }

    return true;
}

static bool readName(struct reader *r, const struct cell *cell,
                     const int length, struct mapPicture *picture)
{
    struct mapName name = { 0 };

    if (!readPoint(r, cell, &name.x, &name.y))
        return false;
    for (int i = 0; i < length; i++) {
        const int character = nextByte(r);
        if (character < 0)
            return false;
        if (i < (int)(MAP_NAME_SIZE - 1U))
            name.text[i] = (char)character;
    }

    if (isInside(name.x, name.y) && (picture->nameCount < MAP_NAMES))
        picture->names[picture->nameCount++] = name;
    return true;
}

static void drawCell(struct reader *r, const struct cell *cell,
                     struct mapPicture *picture)
{
    bool more = true;

    while (more) {
        const int kind = nextByte(r);
        const int count = nextByte(r);
        if ((kind < 0) || (count < 0))
            return;

        if (kind == MAP_PLACE)
            more = readName(r, cell, count, picture);
        else
            more = (kind >= MAP_MINOR) && (kind <= MAP_WATER)
                && readLine(r, cell, (uint8_t)kind, count, picture);
    }
}

static int readAt(struct fsFile *file, const uint32_t place, void *data,
                  const size_t size)
{
    int ret = fs_seek(file, place);
    if (ret < 0)
        return ret;

    ret = fs_read(file, data, size);
    if (ret < 0)
        return ret;

    return (ret == (int)size) ? 0 : -EBADMSG;
}

/*
 * The level for a scale: the first one that is not too fine.
 */
static int findLevel(struct fsFile *file, const struct projection *p,
                     struct mapLevel *level)
{
    struct mapHeader header;
    const int ret = readAt(file, 0, &header, sizeof(header));
    if (ret < 0)
        return ret;
    if ((memcmp(header.magic, "OMAP", sizeof(header.magic)) != 0)
        || (header.version != MAP_VERSION) || (header.levels == 0U)
        || (header.levels > LEVELS_MAX))
        return -EBADMSG;

    for (size_t i = 0; i < header.levels; i++) {
        const int error = readAt(file, sizeof(header) + (i * sizeof(*level)),
                                 level, sizeof(*level));
        if (error < 0)
            return error;
        if ((level->height == 0U) || (level->height > CELL_MAX)
            || (level->width == 0U) || (level->width > CELL_MAX))
            return -EBADMSG;
        if (((float)level->width * p->perLongitude * CELLS_ACROSS) >= MAP_WIDTH)
            break;
    }

    return 0;
}

/*
 * First cell of a row or column in a view, 0 to count.
 */
static uint16_t firstCell(const float edge, const uint32_t size,
                          const uint16_t count)
{
    const float cell = floorf(edge / (float)size);

    if (cell <= 0.0f)
        return 0;

    return (cell >= (float)count) ? count : (uint16_t)cell;
}

static int drawLevel(struct fsFile *file, const struct projection *p,
                     const struct mapLevel *level, struct mapPicture *picture)
{
    const float halfWidth = (float)(MAP_WIDTH / 2U) / p->perLongitude;
    const float halfHeight = (float)(MAP_HEIGHT / 2U) / p->perLatitude;
    const float east = (float)(p->longitude - level->west);
    const float north = (float)(p->latitude - level->south);
    const uint16_t column = firstCell(east - halfWidth, level->width,
                                      level->columns);
    const uint16_t lastColumn = firstCell(
        east + halfWidth + (float)level->width, level->width, level->columns);
    const uint16_t lastRow = firstCell(
        north + halfHeight + (float)level->height, level->height, level->rows);
    size_t cells = 0;

    for (uint16_t row =
             firstCell(north - halfHeight, level->height, level->rows);
         row < lastRow; row++) {
        for (uint16_t i = column; i < lastColumn; i++) {
            uint32_t places[2];
            const uint32_t number = ((uint32_t)row * level->columns) + i;
            const int ret = readAt(file, level->index + (number * 4U), places,
                                   sizeof(places));
            if (ret < 0)
                return ret;
            if (places[1] <= places[0])
                continue;
            if (++cells > CELLS_READ)
                return 0;

            const int error = fs_seek(file, places[0]);
            if (error < 0)
                return error;
            struct reader r = { .file = file, .left = places[1] - places[0] };
            const int32_t west = level->west + (int32_t)(i * level->width);
            const int32_t south = level->south + (int32_t)(row * level->height);
            const struct cell cell = {
                .x = toX(p, west),
                .y = toY(p, south),
                .width = (float)level->width * p->perLongitude,
                .height = (float)level->height * p->perLatitude,
            };
            drawCell(&r, &cell, picture);
        }
    }

    return 0;
}

int map_draw(const struct mapView *view, struct mapPicture *picture)
{
    struct projection p;
    struct mapLevel level;
    struct fsFile *file;

    memset(picture, 0, sizeof(*picture));
    int ret = fs_open(&file, MAP_FILE, FS_O_READ);
    if (ret < 0)
        return ret;

    setUp(&p, view);
    ret = findLevel(file, &p, &level);
    if (ret == 0)
        ret = drawLevel(file, &p, &level, picture);
    fs_close(file);
    if (ret < 0)
        memset(picture, 0, sizeof(*picture));

    return ret;
}
