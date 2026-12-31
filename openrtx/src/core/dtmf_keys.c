/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/dtmf_keys.h"
#include "protocols/data/dtmf.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLE_RATE 8000
#define LEAD_SAMPLES (SAMPLE_RATE / 20) ///< 50 ms, the voice and it apart.
#define HOLD_SAMPLES (SAMPLE_RATE / 2)  ///< Waits this long for a digit.
#define QUEUE_SIZE 16                   ///< A power of two.

struct sender {
    struct dtmf_generator gen;
    char digit;    ///< Being sent.
    bool sounding; ///< gen has samples left.
    size_t quiet;  ///< Samples since the last digit.
};

// One writer, the UI, and one reader at a time: the loop or the rtx thread
static char queue[QUEUE_SIZE];
static uint8_t head; ///< Digits written.
static uint8_t tail; ///< Digits read.
static struct sender *tx;

void dtmfKeys_press(const char digit)
{
    if ((uint8_t)(head - tail) >= QUEUE_SIZE)
        return;

    queue[head % QUEUE_SIZE] = digit;
    head++;
}

bool dtmfKeys_pending(void)
{
    return head != tail;
}

int dtmfKeys_start(void)
{
    free(tx);
    tx = (struct sender *)calloc(1, sizeof(struct sender));

    return (tx == NULL) ? -ENOMEM : 0;
}

/*
 * Take the next digit of the queue.
 */
static void nextDigit(const bool first)
{
    tx->digit = queue[tail % QUEUE_SIZE];
    tx->sounding = dtmf_init(&tx->gen, &tx->digit, 1, SAMPLE_RATE);
    tx->gen.leadSamples = first ? LEAD_SAMPLES : 0;
    tx->quiet = 0;
    tail++;
}

bool dtmfKeys_samples(int16_t *samples, size_t count)
{
    const bool first = (tx->gen.digits == NULL);

    if ((tx->sounding == false) && dtmfKeys_pending())
        nextDigit(first);

    size_t made = 0;
    if (tx->sounding)
        made = dtmf_render(&tx->gen, samples, count);

    memset(samples + made, 0x00, (count - made) * sizeof(int16_t));
    if (made < count) {
        tx->sounding = false;
        tx->quiet += count - made;
    }

    return tx->quiet < HOLD_SAMPLES;
}

bool dtmfKeys_sending(void)
{
    return dtmfKeys_pending() || ((tx != NULL) && tx->sounding);
}

void dtmfKeys_stop(void)
{
    tail = head;
    free(tx);
    tx = NULL;
}
