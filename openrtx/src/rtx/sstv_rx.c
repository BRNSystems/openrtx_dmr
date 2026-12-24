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
    uint8_t first;
    uint8_t count;
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct rowQueue *queue;
static struct sstvRxStatus rxStatus;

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
    rxStatus.headers++;
    rxStatus.vis = vis;
    rxStatus.supported = (mode != NULL) ? 1 : 0;
    if (mode != NULL) {
        rxStatus.mode = mode;
        rxStatus.pictures++;
        if (queue != NULL)
            queue->count = 0;
    }
    pthread_mutex_unlock(&mutex);
}

void sstvRx_pushRow(const uint16_t row, const uint8_t *rgb, const size_t width)
{
    pthread_mutex_lock(&mutex);
    if ((queue != NULL) && (queue->count < QUEUE_ROWS)) {
        const uint8_t slot = (queue->first + queue->count) % QUEUE_ROWS;
        struct queuedRow *entry = &queue->rows[slot];

        entry->row = row;
        memset(entry->pixels, 0, sizeof(entry->pixels));
        for (size_t x = 0; (x < width) && (x < SSTV_RX_WIDTH); x++) {
            const uint8_t *px = &rgb[3 * x];
            entry->pixels[x] = ((px[0] >> 3) << 11) | ((px[1] >> 2) << 5)
                             | (px[2] >> 3);
        }

        queue->count++;
    }
    pthread_mutex_unlock(&mutex);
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

void sstvRx_getStatus(struct sstvRxStatus *status)
{
    pthread_mutex_lock(&mutex);
    *status = rxStatus;
    pthread_mutex_unlock(&mutex);
}
