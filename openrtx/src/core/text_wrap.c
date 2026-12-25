/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdbool.h>
#include "core/text_wrap.h"

size_t text_wrap(const char *text, const uint16_t width,
                 uint16_t (*charWidth)(const char c), struct textLine *lines,
                 const size_t max)
{
    size_t count = 0;
    const char *p = text;

    while (*p != '\0') {
        const char *start = p;
        const char *space = NULL;
        uint32_t used = 0;

        // As many characters as fit, at least one
        while ((*p != '\0') && (*p != '\n')) {
            const uint16_t w = charWidth(*p);
            if (((used + w) > width) && (p > start))
                break;
            if (*p == ' ')
                space = p;
            used += w;
            p++;
        }

        const char *end = p;
        const char *next = p;
        const bool wrapped = (*p != '\0') && (*p != '\n');
        if (*p == '\n') {
            next = p + 1;
        } else if (wrapped && (*p == ' ')) {
            next = p + 1;
        } else if (wrapped && (space != NULL)) {
            end = space;
            next = space + 1;
        }

        while ((end > start) && (end[-1] == ' '))
            end--;
        if (wrapped) {
            while (*next == ' ')
                next++;
        }

        if (count < max) {
            lines[count].start = start;
            lines[count].len = (size_t)(end - start);
        }
        count++;
        p = next;
    }

    return count;
}
