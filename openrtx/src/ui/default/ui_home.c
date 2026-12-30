/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/graphics.h"
#include "core/theme.h"
#include "ui/ui_default.h"
#include <stdint.h>

/*
 * Digits of seven segments: tall and narrow, as none of the fonts is, so
 * that a frequency fills the width of the screen.
 */
#define MHZ 1000000U
#define KHZ 1000U
#define HZ_10 10U
#define DIGIT_GAP 3    ///< Pixels between digits.
#define DIGIT_WIDTH 17
#define DIGIT_STROKE 4 ///< Pixels a segment is thick.
#define SMALL_WIDTH 10 ///< The last two digits, of 100 and 10 Hz.
#define SMALL_STROKE 2
#define SMALL_HEIGHT(h) (((h) * 3) / 5)

/// Segments of a digit: top, right upper and lower, bottom, left lower and
/// upper, middle; the top in the lowest bit.
static const uint8_t digitSegments[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
};

/*
 * Size of a digit on the screen.
 */
struct digitSize {
    uint8_t width;
    uint8_t height;
    uint8_t stroke;
};

static void drawDigit(const point_t pos, const struct digitSize *size,
                      const uint8_t digit)
{
    const uint8_t segments = digitSegments[digit];
    const color_t color = theme_color(THEME_TEXT);
    const int16_t right = pos.x + size->width - size->stroke;
    const int16_t bottom = pos.y + size->height - size->stroke;
    const int16_t middle = pos.y + (size->height - size->stroke) / 2;
    const uint16_t upper = middle + size->stroke - pos.y;
    const uint16_t lower = pos.y + size->height - middle;
    const struct {
        point_t start;
        uint16_t width;
        uint16_t height;
    } bars[] = {
        { { pos.x, pos.y }, size->width, size->stroke },
        { { right, pos.y }, size->stroke, upper },
        { { right, middle }, size->stroke, lower },
        { { pos.x, bottom }, size->width, size->stroke },
        { { pos.x, middle }, size->stroke, lower },
        { { pos.x, pos.y }, size->stroke, upper },
        { { pos.x, middle }, size->width, size->stroke },
    };

    for (uint8_t i = 0; i < 7; i++) {
        if ((segments & (1U << i)) != 0)
            gfx_drawRect(bars[i].start, bars[i].width, bars[i].height, color,
                         true);
    }
}

/*
 * Draw a number of a fixed count of digits; returns the x after them.
 */
static int16_t drawNumber(point_t pos, const struct digitSize *size,
                          uint32_t divider, const uint32_t number)
{
    for (; divider > 0; divider /= 10) {
        drawDigit(pos, size, (number / divider) % 10);
        pos.x += size->width + DIGIT_GAP;
    }

    return pos.x;
}

void _ui_drawLargeFrequency(const freq_t freq, const int16_t top,
                            const uint8_t height)
{
    const struct digitSize large = { DIGIT_WIDTH, height, DIGIT_STROKE };
    const struct digitSize small = { SMALL_WIDTH, SMALL_HEIGHT(height),
                                     SMALL_STROKE };
    const uint16_t width = (6 * (DIGIT_WIDTH + DIGIT_GAP))
                         + (DIGIT_STROKE + DIGIT_GAP) + (2 * SMALL_WIDTH)
                         + DIGIT_GAP;
    point_t pos = { (int16_t)((CONFIG_SCREEN_WIDTH - width) / 2), top };

    pos.x = drawNumber(pos, &large, 100, freq / MHZ);

    const point_t dot = { pos.x, (int16_t)(top + height - DIGIT_STROKE) };
    gfx_drawRect(dot, DIGIT_STROKE, DIGIT_STROKE, theme_color(THEME_TEXT),
                 true);
    pos.x += DIGIT_STROKE + DIGIT_GAP;

    pos.x = drawNumber(pos, &large, 100, (freq % MHZ) / KHZ);
    pos.y += large.height - small.height;
    drawNumber(pos, &small, 10, (freq % KHZ) / HZ_10);
}
