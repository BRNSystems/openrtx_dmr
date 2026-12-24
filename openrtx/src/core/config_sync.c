/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stddef.h>
#include "core/codeplug_csv.h"
#include "core/config_file.h"
#include "core/config_sync.h"
#include "core/text_file.h"
#include "core/utils.h"

static const struct {
    const char *path;
    uint8_t bit;
} files[] = {
    { CODEPLUG_CSV_CONTACTS, CONFIG_FILE_CONTACTS },
    { CODEPLUG_CSV_CHANNELS, CONFIG_FILE_CHANNELS },
    { CODEPLUG_CSV_ZONES, CONFIG_FILE_ZONES },
    { CONFIG_SETTINGS_PATH, CONFIG_FILE_SETTINGS },
};

static struct textStamp marks[ARRAY_SIZE(files)];

void configSync_mark(void)
{
    for (size_t i = 0; i < ARRAY_SIZE(files); i++)
        marks[i] = textFile_stamp(files[i].path);
}

uint8_t configSync_changed(void)
{
    uint8_t changed = 0;

    for (size_t i = 0; i < ARRAY_SIZE(files); i++) {
        const struct textStamp now = textFile_stamp(files[i].path);
        if (!textFile_sameStamp(&now, &marks[i]))
            changed |= files[i].bit;
    }

    return changed;
}
