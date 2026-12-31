/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/data_heard.h"
#include <pthread.h>
#include <string.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct dataHeard last;

/*
 * Bytes kept of a packet.
 */
static size_t kept(const struct dataHeard *heard)
{
    return (heard->len < DATA_HEARD_BYTES) ? heard->len : DATA_HEARD_BYTES;
}

void dataHeard_note(const struct dataHeard *heard, const uint8_t *data)
{
    pthread_mutex_lock(&mutex);
    const uint32_t generation = last.generation + 1;
    last = *heard;
    last.generation = generation;
    memcpy(last.data, data, kept(heard));
    pthread_mutex_unlock(&mutex);
}

void dataHeard_last(struct dataHeard *heard)
{
    pthread_mutex_lock(&mutex);
    *heard = last;
    pthread_mutex_unlock(&mutex);
}

void dataHeard_hex(const struct dataHeard *heard, char *out,
                   const size_t size)
{
    static const char digits[] = "0123456789abcdef";
    size_t pos = 0;

    for (size_t i = 0; (i < kept(heard)) && ((pos + 2) < size); i++) {
        out[pos++] = digits[heard->data[i] >> 4];
        out[pos++] = digits[heard->data[i] & 0x0F];
    }
    out[pos] = '\0';
}
