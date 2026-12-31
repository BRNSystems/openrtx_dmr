/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The body of help_source.c and help_source_plus.c: core/settings_help.c
 * again, under other names, to reach its table of plain texts.
 * HELP_NAME(name) makes the names of one variant.
 */

#define settings_help HELP_NAME(help)
#define settings_helpLabel HELP_NAME(label)
#define settings_helpChoice HELP_NAME(choice)
#define settings_helpFind HELP_NAME(find)
#define settings_sectionHelp HELP_NAME(section)

#include "../../openrtx/src/core/settings_help.c"

const char *HELP_NAME(plain)(const uint16_t id, const int part)
{
    const char *const parts[] = {
        help[id].where,
        help[id].text,
        help[id].choices,
    };

    return parts[part];
}
