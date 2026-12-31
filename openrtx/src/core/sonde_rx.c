/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sonde_rx.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CM_PER_DM 10 ///< Centimetres in a tenth of a metre.
#define DM_PER_M 10  ///< Tenths in a metre.
#define KMH_PER_CMS(x) (((x) * 36U + 500U) / 1000U)

/**
 * The list, newest first.
 */
struct sondeList {
    size_t count;                            ///< Entries used.
    struct sondeHeard entries[SONDE_RX_MAX]; ///< The sondes.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct sondeList *list;

int sondeRx_open(void)
{
    struct sondeList *fresh = calloc(1, sizeof(*fresh));

    pthread_mutex_lock(&mutex);
    list = fresh;
    pthread_mutex_unlock(&mutex);

    return (fresh != NULL) ? 0 : -ENOMEM;
}

void sondeRx_close(void)
{
    pthread_mutex_lock(&mutex);
    struct sondeList *old = list;
    list = NULL;
    pthread_mutex_unlock(&mutex);

    free(old);
}

/*
 * Place of a sonde in the list: its own, or that of the oldest.
 */
static size_t findPlace(const char *serial)
{
    size_t place = 0;

    while ((place < list->count)
           && (strcmp(list->entries[place].data.serial, serial) != 0))
        place++;

    if (place < list->count)
        return place;
    if (list->count < SONDE_RX_MAX)
        list->count++;

    return list->count - 1U;
}

void sondeRx_add(const struct rs41_data *data, const uint32_t tick)
{
    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        const size_t place = findPlace(data->serial);

        memmove(&list->entries[1], &list->entries[0],
                place * sizeof(list->entries[0]));
        list->entries[0].tick = tick;
        list->entries[0].data = *data;
    }
    pthread_mutex_unlock(&mutex);
}

int sondeRx_get(const size_t index, struct sondeHeard *heard)
{
    int ret = -EPERM;

    pthread_mutex_lock(&mutex);
    if (list != NULL) {
        ret = -ENOENT;
        if (index < list->count) {
            *heard = list->entries[index];
            ret = 0;
        }
    }
    pthread_mutex_unlock(&mutex);

    return ret;
}

void sondeRx_describe(const struct rs41_data *data, char *text,
                      const size_t size)
{
    if (!data->hasPosition) {
        sniprintf(text, size, "%s",
                  data->encrypted ? "Encrypted" : "No position");
        return;
    }

    const int climb = data->climb / CM_PER_DM;
    sniprintf(text, size, "%ldm %c%d.%dm/s %ukm/h", (long)data->altitude,
              (climb < 0) ? '-' : '+', abs(climb) / DM_PER_M,
              abs(climb) % DM_PER_M, (unsigned int)KMH_PER_CMS(data->speed));
}
