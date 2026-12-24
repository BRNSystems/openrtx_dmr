/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FS_PATH_H
#define FS_PATH_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Text of the absolute paths of core/fs.h: "/" is the root, components are
 * separated by one '/', and no path but the root ends in '/'. These
 * functions make no file system call. See docs/specs/flash-files.md, "File
 * browser".
 */

/**
 * Join a directory and a name: "/" and "a" give "/a", "/log" and "a" give
 * "/log/a".
 *
 * @param out: destination, NUL terminated on success.
 * @param size: bytes of out.
 * @param dir: absolute path of a directory.
 * @param name: name inside it.
 * @return 0 on success, -ENAMETOOLONG if the path does not fit out or is
 * longer than FS_PATH_MAX.
 */
int fspath_join(char *out, const size_t size, const char *dir,
                const char *name);

/**
 * Cut the last component off a path, in place: "/log/a" becomes "/log",
 * "/log" becomes "/"; "/" stays "/".
 *
 * @param path: absolute path.
 */
void fspath_parent(char *path);

/**
 * @param path: absolute path.
 * @return the last component of path, inside it; "" for the root.
 */
const char *fspath_name(const char *path);

/**
 * Check a name for a new file or directory, or a rename.
 *
 * @param name: the name.
 * @return 0 if valid, -EINVAL if it is empty, "." or "..", or holds a '/',
 * -ENAMETOOLONG if it is longer than FS_NAME_MAX.
 */
int fspath_checkName(const char *name);

#ifdef __cplusplus
}
#endif

#endif // FS_PATH_H
