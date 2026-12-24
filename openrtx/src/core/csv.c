/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdbool.h>
#include <string.h>
#include "core/csv.h"

int csv_split(char *line, char **fields, const size_t max)
{
    size_t count = 0;
    char *in = line;
    char *out = line;

    while (true) {
        char *start = out;
        bool quoted = (*in == '"');

        if (quoted) {
            in++;
            while (true) {
                if (*in == '\0')
                    return -EINVAL;
                if (*in == '"') {
                    if (in[1] != '"')
                        break;
                    in++;
                }
                *out++ = *in++;
            }
            in++;
            // Text between the closing quote and the comma is kept
        }
        while ((*in != ',') && (*in != '\0'))
            *out++ = *in++;

        const bool last = (*in == '\0');
        *out++ = '\0';
        in++;
        if (count < max)
            fields[count] = start;
        count++;
        if (last)
            break;
    }

    return (int)((count < max) ? count : max);
}

static bool needsQuotes(const char *text)
{
    const size_t len = strlen(text);

    return (len > 0)
        && ((strpbrk(text, ",\"") != NULL) || (text[0] == ' ')
            || (text[len - 1] == ' '));
}

int csv_append(char *line, const size_t size, const char *text)
{
    size_t len = strlen(line);
    const bool quote = needsQuotes(text);

    if ((len > 0) && (len < (size - 1)))
        line[len++] = ',';
    if (quote && (len < (size - 1)))
        line[len++] = '"';
    for (const char *p = text; *p != '\0'; p++) {
        const size_t need = (quote && (*p == '"')) ? 2 : 1;
        if ((len + need) >= size) {
            line[len] = '\0';
            return -ENOSPC;
        }
        if (need == 2)
            line[len++] = '"';
        line[len++] = *p;
    }
    if (quote) {
        if ((len + 1) >= size) {
            line[len] = '\0';
            return -ENOSPC;
        }
        line[len++] = '"';
    }
    line[len] = '\0';

    return 0;
}
