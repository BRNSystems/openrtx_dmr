/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/sstv_rx.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

// Rows arrive at most every 0.2 s and the UI drains them every 25 ms
#define QUEUE_ROWS 4U

struct queuedRow {
    uint16_t pixels[SSTV_RX_WIDTH];
    uint16_t row;
};

struct rowQueue {
    struct queuedRow rows[QUEUE_ROWS];
    uint16_t converted[SSTV_RX_WIDTH]; ///< Last row, decoder thread only.
    uint8_t first;
    uint8_t count;
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct rowQueue *queue;
static struct sstvRxStatus rxStatus;
static const struct sstvRx_sink_ops *sink;

static void convertRow(uint16_t *out, const uint8_t *rgb, const size_t width)
{
    memset(out, 0, SSTV_RX_WIDTH * sizeof(uint16_t));
    for (size_t x = 0; (x < width) && (x < SSTV_RX_WIDTH); x++) {
        const uint8_t *px = &rgb[3 * x];
        out[x] = ((px[0] >> 3) << 11) | ((px[1] >> 2) << 5) | (px[2] >> 3);
    }
}

int sstvRx_open(void)
{
    struct rowQueue *created = malloc(sizeof(struct rowQueue));
    if (created == NULL)
        return -ENOMEM;

    created->first = 0;
    created->count = 0;

    pthread_mutex_lock(&mutex);
    queue = created;
    pthread_mutex_unlock(&mutex);

    return 0;
}

void sstvRx_close(void)
{
    pthread_mutex_lock(&mutex);
    struct rowQueue *closed = queue;
    queue = NULL;
    pthread_mutex_unlock(&mutex);

    free(closed);
}

void sstvRx_header(const uint8_t vis, const char *mode)
{
    pthread_mutex_lock(&mutex);
    const struct sstvRx_sink_ops *target = sink;
    rxStatus.headers++;
    rxStatus.vis = vis;
    rxStatus.supported = (mode != NULL) ? 1 : 0;
    if (mode != NULL) {
        rxStatus.mode = mode;
        rxStatus.pictures++;
        rxStatus.rows = 0;
        rxStatus.lastRow = 0;
        rxStatus.receiving = 1;
        if (queue != NULL)
            queue->count = 0;
    }
    pthread_mutex_unlock(&mutex);

    if ((mode != NULL) && (target != NULL))
        target->start(vis, mode);
}

void sstvRx_end(void)
{
    pthread_mutex_lock(&mutex);
    const struct sstvRx_sink_ops *target = sink;
    const bool receiving = rxStatus.receiving != 0;
    rxStatus.receiving = 0;
    pthread_mutex_unlock(&mutex);

    if (receiving && (target != NULL))
        target->end();
}

void sstvRx_pushRow(const uint16_t row, const uint8_t *rgb, const size_t width)
{
    pthread_mutex_lock(&mutex);
    const struct sstvRx_sink_ops *target = sink;
    rxStatus.rows++;
    rxStatus.lastRow = row;
    if (queue == NULL) {
        pthread_mutex_unlock(&mutex);
        return;
    }

    const uint16_t *converted = queue->converted;
    convertRow(queue->converted, rgb, width);
    if (queue->count < QUEUE_ROWS) {
        const uint8_t slot = (queue->first + queue->count) % QUEUE_ROWS;
        struct queuedRow *entry = &queue->rows[slot];

        entry->row = row;
        memcpy(entry->pixels, queue->converted, sizeof(entry->pixels));
        queue->count++;
    }
    pthread_mutex_unlock(&mutex);

    // The queue is freed only after the decoder thread has ended
    if (target != NULL)
        target->row(row, converted);
}

size_t sstvRx_popRows(const sstvRx_drawFn draw)
{
    size_t drawn = 0;

    pthread_mutex_lock(&mutex);
    while ((queue != NULL) && (queue->count > 0)) {
        const struct queuedRow *entry = &queue->rows[queue->first];

        draw(entry->row, entry->pixels);
        queue->first = (queue->first + 1) % QUEUE_ROWS;
        queue->count--;
        drawn++;
    }
    pthread_mutex_unlock(&mutex);

    return drawn;
}

void sstvRx_setShown(const bool shown)
{
    pthread_mutex_lock(&mutex);
    rxStatus.shown = shown ? 1 : 0;
    pthread_mutex_unlock(&mutex);
}

void sstvRx_setSink(const struct sstvRx_sink_ops *ops)
{
    pthread_mutex_lock(&mutex);
    sink = ops;
    pthread_mutex_unlock(&mutex);
}

void sstvRx_getStatus(struct sstvRxStatus *status)
{
    pthread_mutex_lock(&mutex);
    *status = rxStatus;
    pthread_mutex_unlock(&mutex);
}
