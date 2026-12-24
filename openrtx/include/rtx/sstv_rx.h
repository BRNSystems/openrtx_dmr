/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_RX_H
#define SSTV_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Hand-over of received SSTV picture rows from the SSTV decoder thread to the
 * UI thread: a small queue of rows, allocated while SSTV receive runs, and the
 * receiver status. See docs/specs/sstv-rx.md.
 */

#define SSTV_RX_WIDTH 160U  ///< Pixels in a row.
#define SSTV_RX_HEIGHT 128U ///< Rows in a picture.

/**
 * Status of the SSTV receiver.
 */
struct sstvRxStatus {
    const char *mode;      ///< Mode of the last picture, NULL before the first.
    uint16_t pictures;     ///< Pictures started since boot.
    uint16_t headers;      ///< VIS headers received since boot.
    uint8_t vis;           ///< Last VIS code, supported or not.
    uint8_t supported : 1, ///< Last VIS code is a supported mode.
        _reserved     : 7;
};

/**
 * Receives one queued row.
 *
 * @param row: row index, 0 to SSTV_RX_HEIGHT - 1.
 * @param pixels: SSTV_RX_WIDTH pixels, RGB565.
 */
typedef void (*sstvRx_drawFn)(uint16_t row, const uint16_t *pixels);

/**
 * Allocate the row queue. Called when SSTV receive starts.
 *
 * @return 0 on success, -ENOMEM when out of memory.
 */
int sstvRx_open(void);

/**
 * Free the row queue. Called when SSTV receive stops, after the decoder
 * thread has ended.
 */
void sstvRx_close(void);

/**
 * Record a VIS header. A supported mode starts a new picture and drops the
 * rows still queued from the previous one.
 *
 * @param vis: VIS code.
 * @param mode: short mode name, NULL when the code is not supported.
 */
void sstvRx_header(const uint8_t vis, const char *mode);

/**
 * Queue a finished row. Dropped when the queue is full or not open.
 *
 * @param row: row index, 0 to SSTV_RX_HEIGHT - 1.
 * @param rgb: width pixels of three bytes (red, green, blue).
 * @param width: pixels in rgb, at most SSTV_RX_WIDTH.
 */
void sstvRx_pushRow(const uint16_t row, const uint8_t *rgb, const size_t width);

/**
 * Pass every queued row to draw, oldest first, and remove it from the queue.
 *
 * @param draw: row receiver, called with the queue locked.
 * @return the number of rows passed to draw.
 */
size_t sstvRx_popRows(const sstvRx_drawFn draw);

/**
 * Read the receiver status.
 *
 * @param status: filled with the current status.
 */
void sstvRx_getStatus(struct sstvRxStatus *status);

#ifdef __cplusplus
}
#endif

#endif // SSTV_RX_H
