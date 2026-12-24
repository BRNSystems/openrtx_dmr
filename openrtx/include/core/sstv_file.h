/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_FILE_H
#define SSTV_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "core/datetime.h"
#include "core/fs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Saved SSTV pictures: one 160 x 128 bitmap per file in SSTV_FILE_DIR, 16 bits
 * per pixel (RGB565), rows top-down, see docs/specs/sstv-save.md. The file
 * functions return 0, or a count, on success and a negative errno value on
 * failure, as the core/fs.h calls they make.
 */

#define SSTV_FILE_DIR "/sstv"      ///< Directory of the pictures.
#define SSTV_FILE_WIDTH 160U       ///< Pixels in a row.
#define SSTV_FILE_HEIGHT 128U      ///< Rows in a picture.
#define SSTV_FILE_HEADER_BYTES 66U ///< Bytes before the first row.
#define SSTV_FILE_ROW_BYTES (SSTV_FILE_WIDTH * 2U) ///< Bytes of a row.
#define SSTV_FILE_BYTES \
    (SSTV_FILE_HEADER_BYTES + (SSTV_FILE_HEIGHT * SSTV_FILE_ROW_BYTES))
#define SSTV_FILE_NAME_MAX 31U       ///< Bytes of a name, without the NUL.
#define SSTV_FILE_NUMBER_MAX 99999UL ///< Highest picture number.

/**
 * A saved picture, as listed.
 */
struct sstvFileName {
    uint32_t number;                   ///< Picture number, from the name.
    char name[SSTV_FILE_NAME_MAX + 1]; ///< File name in SSTV_FILE_DIR.
};

/**
 * The pictures of SSTV_FILE_DIR.
 */
struct sstvFileScan {
    uint32_t count;   ///< Pictures in the directory.
    uint32_t lowest;  ///< Lowest picture number, 0 without pictures.
    uint32_t highest; ///< Highest picture number, 0 without pictures.
    char oldest[SSTV_FILE_NAME_MAX + 1]; ///< Name of the lowest number.
};

/**
 * Fill the header of a picture file.
 *
 * @param header: SSTV_FILE_HEADER_BYTES bytes.
 */
void sstvFile_header(uint8_t *header);

/**
 * Create a picture file in SSTV_FILE_DIR, creating the directory if needed,
 * and write its header.
 *
 * @param file: set to the file, open for writing.
 * @param name: file name, from sstvFile_name().
 * @return 0 on success, -EEXIST if the file exists, or the errors of the
 * file system.
 */
int sstvFile_create(struct fsFile **file, const char *name);

/**
 * Append a row to a picture file.
 *
 * @param file: file from sstvFile_create().
 * @param pixels: SSTV_FILE_WIDTH pixels, RGB565; NULL writes a black row.
 * @return 0 on success, a negative errno value otherwise (-ENOSPC).
 */
int sstvFile_writeRow(struct fsFile *file, const uint16_t *pixels);

/**
 * Open a picture file of SSTV_FILE_DIR for reading and check its header.
 *
 * @param file: set to the file on success.
 * @param name: file name.
 * @return 0 on success, -EINVAL if the file is not a picture of this format,
 * or the errors of the file system.
 */
int sstvFile_open(struct fsFile **file, const char *name);

/**
 * Read a row of a picture file. The rows past the end of a short file (still
 * written, or cut by a power loss) read as black.
 *
 * @param file: file from sstvFile_open().
 * @param row: row index, below SSTV_FILE_HEIGHT.
 * @param pixels: filled with SSTV_FILE_WIDTH pixels, RGB565.
 * @return 0 on success, a negative errno value otherwise.
 */
int sstvFile_readRow(struct fsFile *file, const uint16_t row, uint16_t *pixels);

/**
 * Make the name of a picture: "NNNNN_YYYYMMDD-HHMM_mode.bmp", or
 * "NNNNN_mode.bmp" without a time, the mode in lower case.
 *
 * @param name: SSTV_FILE_NAME_MAX + 1 bytes.
 * @param number: picture number, 1 to SSTV_FILE_NUMBER_MAX.
 * @param time: local time of the picture, NULL for none; a time out of range
 * (a clock never set) is left out.
 * @param mode: mode name, as in the mode table; cut to 7 characters.
 */
void sstvFile_name(char *name, const uint32_t number, const datetime_t *time,
                   const char *mode);

/**
 * Picture number of a file name.
 *
 * @param name: file name.
 * @return the number, or -EINVAL when the name is not one of a picture (five
 * digits and "_" first, ".bmp" last).
 */
int32_t sstvFile_number(const char *name);

/**
 * Count the pictures of SSTV_FILE_DIR and find the lowest and highest numbers.
 *
 * @param scan: filled on success; all zero when the directory is missing.
 * @return 0 on success, a negative errno value otherwise.
 */
int sstvFile_scan(struct sstvFileScan *scan);

/**
 * Remove the oldest pictures until at most keep are left. Other files of the
 * directory are left alone.
 *
 * @param keep: pictures to keep.
 * @return the number of pictures removed, or a negative errno value.
 */
int sstvFile_prune(const uint32_t keep);

/**
 * The newest pictures, newest first.
 *
 * @param names: room for max entries.
 * @param max: entries to return at most.
 * @return the number of entries filled, or a negative errno value; 0 when the
 * directory is missing.
 */
int sstvFile_list(struct sstvFileName *names, const size_t max);

#ifdef __cplusplus
}
#endif

#endif // SSTV_FILE_H
