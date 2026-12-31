/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// codec2 system library has a weird include prefix
#if defined(PLATFORM_LINUX)
#include <codec2/codec2.h>
#else
#include "codec2.h"
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "core/codec2_state.h"
#include "core/utils.h"

/*
 * What codec2_create() allocates in 3200 mode on a 32 bit target, in its
 * order, with some bytes to spare each: sizeof() of its private structures
 * and the sizes of kiss_fft_alloc() and kiss_fftr_alloc() for 512 points.
 */
static const uint16_t blocks[] = {
    4416, // struct CODEC2
    656,  // Pn
    656,  // Sn_
    1296, // w
    1296, // Sn
    4384, // fft_fwd_cfg
    5408, // fftr_fwd_cfg
    5408, // fftr_inv_cfg
    1776, // NLP
    4384, // fft_cfg of the NLP
    1696, // bpf_buf
};

/**
 * Try the allocations of codec2_create(): the free heap alone does not tell,
 * as it may be in pieces.
 *
 * @return true if all of them fit.
 */
static bool enoughMemory(void)
{
    void *taken[ARRAY_SIZE(blocks)];
    size_t count = 0;

    while (count < ARRAY_SIZE(blocks)) {
        taken[count] = malloc(blocks[count]);
        if (taken[count] == NULL)
            break;
        count++;
    }

    const bool enough = (count == ARRAY_SIZE(blocks));
    while (count > 0)
        free(taken[--count]);

    return enough;
}

struct CODEC2 *codec2State_create(void)
{
    if (!enoughMemory())
        return NULL;

    return codec2_create(CODEC2_MODE_3200);
}
