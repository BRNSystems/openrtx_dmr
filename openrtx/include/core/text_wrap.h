/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TEXT_WRAP_H
#define TEXT_WRAP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * One line of a wrapped text, pointing into the text.
 */
struct textLine {
    const char *start; ///< First character.
    size_t len;        ///< Characters, without the break.
};

/**
 * Split a text into lines no wider than a width: at each '\n', else at the
 * last space that fits, else inside a word too long for a whole line.
 * The spaces at a break are dropped, the indent after a '\n' is kept.
 *
 * @param text: NUL-terminated text.
 * @param width: line width, in the units of charWidth.
 * @param charWidth: width of one character, as a proportional font draws it.
 * @param lines: receives the first max lines; may be NULL when max is 0.
 * @param max: size of lines.
 * @return the number of lines of the whole text, which can exceed max.
 */
size_t text_wrap(const char *text, const uint16_t width,
                 uint16_t (*charWidth)(const char c), struct textLine *lines,
                 const size_t max);

#ifdef __cplusplus
}
#endif

#endif // TEXT_WRAP_H
