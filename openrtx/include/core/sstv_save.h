/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_SAVE_H
#define SSTV_SAVE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Saver of received SSTV pictures to the file system (core/sstv_file.h), see
 * docs/specs/sstv-save.md. It is the picture sink of rtx/sstv_rx.h: the
 * decoder thread hands it the rows, a thread of its own writes them.
 */

/**
 * Choices of settings_t sstv_save.
 */
enum sstvSaveMode {
    SSTV_SAVE_OFF = 0,  ///< Pictures are not saved.
    SSTV_SAVE_ON = 1,   ///< Pictures with SSTV_SAVE_MIN_ROWS rows are kept.
    SSTV_SAVE_FULL = 2, ///< Pictures with SSTV_SAVE_FULL_ROWS rows are kept.
};

#define SSTV_SAVE_MODES 3U       ///< Choices of settings_t sstv_save.
#define SSTV_SAVE_MIN_ROWS 16U   ///< Rows a picture needs with SSTV_SAVE_ON.
#define SSTV_SAVE_FULL_ROWS 120U ///< Rows a picture needs with SSTV_SAVE_FULL.
#define SSTV_SAVE_KEEPS 5U       ///< Choices of settings_t sstv_keep.

/**
 * Attach the saver to the SSTV receiver. Called once at boot, after the file
 * system is mounted. Whether a picture is saved is decided at its start, from
 * settings_t sstv_save.
 */
void sstvSave_init(void);

/**
 * Pictures kept in the directory for a choice of settings_t sstv_keep.
 *
 * @param index: settings_t sstv_keep, below SSTV_SAVE_KEEPS (larger values
 * give the largest count).
 * @return 5, 10, 20, 50 or 100.
 */
uint32_t sstvSave_keepCount(const uint8_t index);

/**
 * @return true while the saver thread runs: a picture is being written or
 * its file being completed.
 */
bool sstvSave_busy(void);

/**
 * The last picture kept.
 *
 * @param name: filled with its file name, SSTV_FILE_NAME_MAX + 1 bytes, ""
 * without one.
 * @param mode: set to the name of its SSTV mode, a static text.
 * @return pictures kept since boot, as saved below.
 */
uint16_t sstvSave_last(char *name, const char **mode);

/**
 * Counters of the saver since boot, for the host link and the tests.
 */
struct sstvSaveStats {
    uint16_t saved;       ///< Pictures kept.
    uint16_t discarded;   ///< Pictures removed for too few rows.
    uint16_t failed;      ///< Pictures lost to a file system error.
    uint16_t droppedRows; ///< Rows dropped because the queue was full.
};

/**
 * Read the saver's counters.
 *
 * @param stats: filled with the counters.
 */
void sstvSave_getStats(struct sstvSaveStats *stats);

#ifdef __cplusplus
}
#endif

#endif // SSTV_SAVE_H
