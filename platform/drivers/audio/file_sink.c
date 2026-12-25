/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include "file_sink.h"

/**
 * An open sink.
 */
struct sink {
    FILE *fp;      ///< The file.
    uint64_t next; ///< When the hardware would end the next chunk, us.
    uint8_t idle;  ///< Half to be filled next, circular double mode.
};

static uint64_t nowUs(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ((uint64_t)ts.tv_sec * 1000000ULL) + ((uint64_t)ts.tv_nsec / 1000);
}

static size_t chunk(const struct streamCtx *ctx)
{
    if (ctx->bufMode == BUF_CIRC_DOUBLE)
        return ctx->bufSize / 2;

    return ctx->bufSize;
}

static int fileSink_start(const uint8_t instance, const void *config,
                          struct streamCtx *ctx)
{
    (void)instance;

    if (ctx->running != 0)
        return -EBUSY;

    struct sink *s = calloc(1, sizeof(*s));
    if (s == NULL)
        return -ENOMEM;

    s->fp = fopen(config, "wb");
    if (s->fp == NULL) {
        free(s);
        return -EINVAL;
    }

    ctx->priv = s;
    ctx->running = 1;
    return 0;
}

static int fileSink_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    if (ctx->running == 0)
        return -1;

    const struct sink *s = ctx->priv;
    *buf = ctx->buffer + (s->idle * chunk(ctx));
    return (int)chunk(ctx);
}

static int fileSink_sync(struct streamCtx *ctx, uint8_t dirty)
{
    if (ctx->running == 0)
        return -1;

    struct sink *s = ctx->priv;
    const size_t size = chunk(ctx);

    // Paced as the hardware: each chunk ends a chunk's time after the last,
    // however long the caller took to fill it
    const uint64_t now = nowUs();
    if (s->next == 0)
        s->next = now;
    s->next += (1000000ULL * size) / ctx->sampleRate;
    if (s->next > now)
        usleep((useconds_t)(s->next - now));
    if (dirty)
        fwrite(ctx->buffer + (s->idle * size), sizeof(stream_sample_t), size,
               s->fp);
    fflush(s->fp);
    if (ctx->bufMode == BUF_CIRC_DOUBLE)
        s->idle ^= 1;

    return 0;
}

static void fileSink_close(struct streamCtx *ctx)
{
    if (ctx->running == 0)
        return;

    struct sink *s = ctx->priv;
    fclose(s->fp);
    free(s);
    ctx->priv = NULL;
    ctx->running = 0;
}

#pragma GCC diagnostic ignored "-Wpedantic"
const struct audioDriver file_sink_audio_driver = {
    .start = fileSink_start,
    .data = fileSink_data,
    .sync = fileSink_sync,
    .stop = fileSink_close,
    .terminate = fileSink_close,
};
#pragma GCC diagnostic pop
