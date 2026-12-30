/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TEXT_FILE_H
#define TEXT_FILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/fs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Text files on the flash file system read line by line through one
 * buffer, and written whole through a temporary file and a rename: the
 * configuration files (docs/specs/config-files.md).
 */

/**
 * What a read of a text file found.
 */
struct textReport {
    uint16_t applied;  ///< Lines taken.
    uint16_t skipped;  ///< Lines not understood or refused.
    uint16_t firstBad; ///< Number of the first such line, 0 for none.
};

/**
 * What a file holds, to see a change: its size and a 16-bit CRC, so that
 * a change of the same length goes unseen once in 65536.
 */
struct textStamp {
    int32_t size; ///< Bytes; -1 for a missing file, -2 for a read error.
    uint16_t crc; ///< CCITT CRC of the content.
};

/**
 * Called for each line, without its newline (nor a '\r'), NUL terminated.
 *
 * @param ctx: the caller's context.
 * @param line: the line, which may be changed in place; NULL for a line
 * longer than the buffer, skipped whole.
 * @param lineNo: its number, from 1.
 */
typedef void (*textFile_lineFn)(void *ctx, char *line, uint16_t lineNo);

/**
 * Read a file line by line.
 *
 * @param path: the file.
 * @param line: buffer of a line.
 * @param size: its bytes; a longer line is passed as NULL.
 * @param fn: called for each line.
 * @param ctx: passed to fn.
 * @return 0, or the file system's error (-ENOENT without the file).
 */
int textFile_read(const char *path, char *line, const size_t size,
                  textFile_lineFn fn, void *ctx);

/**
 * @param path: the file.
 * @return its stamp.
 */
struct textStamp textFile_stamp(const char *path);

/**
 * @return true if both stamps describe the same content.
 */
bool textFile_sameStamp(const struct textStamp *a, const struct textStamp *b);

/**
 * Count a line in a report: ret 0 taken, positive nothing to take (a
 * comment), negative refused, which is logged with the file's name.
 *
 * @param report: the report.
 * @param ret: what came of the line.
 * @param name: the file's name, for the log.
 * @param lineNo: the line's number.
 */
void textFile_count(struct textReport *report, const int ret, const char *name,
                    const uint16_t lineNo);

/**
 * Create the temporary file a text file is written to, its directory
 * included.
 *
 * @param file: set to the open file.
 * @param dir: the directory.
 * @param tmp: path of the temporary file.
 * @return 0, -ENODEV without a volume, or the file system's error.
 */
int textFile_create(struct fsFile **file, const char *dir, const char *tmp);

/**
 * Write a NUL terminated text.
 *
 * @return 0, or the file system's error.
 */
int textFile_put(struct fsFile *file, const char *text);

/**
 * Close the temporary file and, if everything went well, rename it over
 * the file; else remove it, the old file staying.
 *
 * @param file: from textFile_create().
 * @param tmp: path of the temporary file.
 * @param path: path of the file.
 * @param ret: 0 if every write succeeded, else the error.
 * @return 0, or the first error.
 */
int textFile_commit(struct fsFile *file, const char *tmp, const char *path,
                    int ret);

/**
 * As textFile_commit(), for a file that was read with lines refused: the new
 * one lacks them, so the old one stays beside it with ".bak" at its end.
 *
 * @param file: from textFile_create().
 * @param tmp: path of the temporary file.
 * @param path: path of the file.
 * @param ret: 0 if every write succeeded, else the error.
 * @param skipped: lines refused, set to 0 once the old file is kept.
 * @return 0, or the first error.
 */
int textFile_commitKeep(struct fsFile *file, const char *tmp, const char *path,
                        int ret, uint16_t *skipped);

#ifdef __cplusplus
}
#endif

#endif // TEXT_FILE_H
