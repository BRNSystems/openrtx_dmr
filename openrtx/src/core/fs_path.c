/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <string.h>
#include "core/fs.h"
#include "core/fs_path.h"

int fspath_join(char *out, const size_t size, const char *dir, const char *name)
{
    const size_t dirLen = strlen(dir);
    const size_t nameLen = strlen(name);
    // The root already ends in the separator
    const size_t sepLen = ((dirLen > 0) && (dir[dirLen - 1] == '/')) ? 0 : 1;
    const size_t len = dirLen + sepLen + nameLen;

    if ((len > FS_PATH_MAX) || (len >= size))
        return -ENAMETOOLONG;

    memcpy(out, dir, dirLen);
    out[dirLen] = '/';
    memcpy(out + dirLen + sepLen, name, nameLen);
    out[len] = '\0';
    return 0;
}

void fspath_parent(char *path)
{
    char *last = strrchr(path, '/');

    if (last == NULL)
        return;

    if (last == path)
        path[1] = '\0';
    else
        *last = '\0';
}

const char *fspath_name(const char *path)
{
    const char *last = strrchr(path, '/');

    return (last == NULL) ? path : last + 1;
}

int fspath_checkName(const char *name)
{
    const size_t len = strlen(name);

    if ((len == 0) || (strcmp(name, ".") == 0) || (strcmp(name, "..") == 0)
        || (strchr(name, '/') != NULL))
        return -EINVAL;

    if (len > FS_NAME_MAX)
        return -ENAMETOOLONG;

    return 0;
}
