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
    uint16_t rows;         ///< Rows received of the last picture.
    uint16_t lastRow;      ///< Index of the last row received.
    uint8_t vis;           ///< Last VIS code, supported or not.
    uint8_t supported : 1, ///< Last VIS code is a supported mode.
        receiving     : 1, ///< The last picture is still being received.
        shown         : 1, ///< The UI shows the last picture.
        _reserved     : 5;
};

/**
 * Receiver of whole pictures, beside the UI: for example a saver that writes
 * each picture to a file. Called on the SSTV decoder thread, outside the
 * queue lock: each call must return quickly (copy the row, write elsewhere),
 * or the decoder misses audio.
 */
struct sstvRx_sink_ops {
    /**
     * A picture starts.
     *
     * @param vis: its VIS code.
     * @param mode: short mode name, as in the mode table.
     */
    void (*start)(uint8_t vis, const char *mode);

    /**
     * A row of the picture is complete. Rows arrive in increasing order; a
     * row may be missing when the signal fades.
     *
     * @param row: row index, 0 to SSTV_RX_HEIGHT - 1.
     * @param pixels: SSTV_RX_WIDTH pixels, RGB565.
     */
    void (*row)(uint16_t row, const uint16_t *pixels);

    /**
     * The picture ended: complete, signal lost, or receive stopped.
     */
    void (*end)(void);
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
 * Record the end of the picture being received: complete, signal lost or
 * receive stopped. Does nothing when no picture is being received.
 */
void sstvRx_end(void);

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
 * Record whether the UI shows the last picture, for the host link.
 *
 * @param shown: true while the picture is on the screen.
 */
void sstvRx_setShown(const bool shown);

/**
 * Attach a picture sink, or detach it with NULL. One sink at a time.
 *
 * @param ops: sink, which must outlive its attachment.
 */
void sstvRx_setSink(const struct sstvRx_sink_ops *ops);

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
