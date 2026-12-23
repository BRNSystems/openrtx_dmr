# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later

# littlefs (BSD-3-Clause), the flash file system of core/fs.c. Every buffer
# comes from core/fs.c (LFS_NO_MALLOC); names are limited to 63 bytes, a
# value stored in the superblock. Users get the same defines through the
# dependency, so that struct lfs_info matches on both sides.
project('littlefs', 'c')

littlefs_args = ['-DLFS_NO_MALLOC',
                 '-DLFS_NAME_MAX=63',
                 '-DLFS_NO_DEBUG',
                 '-DLFS_NO_WARN',
                 '-DLFS_NO_ERROR']

littlefs = static_library('littlefs',
                          ['lfs.c', 'lfs_util.c'],
                          c_args  : littlefs_args + ['-w'],
                          install : false)

littlefs_dep = declare_dependency(include_directories : include_directories('.'),
                                  compile_args        : littlefs_args,
                                  link_with           : littlefs)
