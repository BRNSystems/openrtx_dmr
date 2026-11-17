/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/codec2_dmr.h"
#include "core/crc.h"
// codec2 system library has a weird include prefix
#if defined(PLATFORM_LINUX)
#include <codec2/codec2.h>
#else
#include "codec2.h"
#endif
#include <errno.h>
#include <string.h>

static struct CODEC2 *codec2;

static int codec2Dmr_init(void)
{
    codec2 = codec2_create(CODEC2_MODE_3200);
    if (codec2 == NULL)
        return -ENOMEM;

    return 0;
}

static void codec2Dmr_reset(void)
{
    /*
     * Codec2 has no reset: swap in a new state, and keep the current one if
     * it cannot be allocated.
     */
    struct CODEC2 *fresh = codec2_create(CODEC2_MODE_3200);
    if (fresh == NULL)
        return;

    codec2_destroy(codec2);
    codec2 = fresh;
}

static void codec2Dmr_terminate(void)
{
    codec2_destroy(codec2);
    codec2 = NULL;
}

static void codec2Dmr_encode(int16_t *pcm, uint8_t *frame)
{
    codec2_encode(codec2, frame, pcm);
    frame[CODEC2_DMR_CRC_BYTE] = crc_itu8(frame, CODEC2_DMR_CRC_BYTE);
}

static void codec2Dmr_decode(const uint8_t *frame, int16_t *pcm)
{
    uint8_t crc = crc_itu8(frame, CODEC2_DMR_CRC_BYTE);

    if (crc != frame[CODEC2_DMR_CRC_BYTE]) {
        memset(pcm, 0x00, VOCODER_FRAME_SAMPLES * sizeof(int16_t));
        return;
    }

    codec2_decode(codec2, pcm, frame);
}

const struct vocoder_ops codec2Dmr_ops = {
    .init = codec2Dmr_init,
    .reset = codec2Dmr_reset,
    .terminate = codec2Dmr_terminate,
    .encode = codec2Dmr_encode,
    .decode = codec2Dmr_decode,
};
