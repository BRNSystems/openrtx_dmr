/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/codec2_state.h"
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

/*
 * Created by reset(), on the codec thread, rather than by init(): the rtx
 * thread that calls init() has a 512 byte stack, and codec2_create() needs
 * several kilobytes.
 */
static struct CODEC2 *codec2;

static int codec2Dmr_init(void)
{
    return 0;
}

static void codec2Dmr_reset(void)
{
    // Codec2 has no reset: free the current state, then make a new one
    if (codec2 != NULL)
        codec2_destroy(codec2);

    codec2 = codec2State_create();
}

static void codec2Dmr_terminate(void)
{
    // No call since init(): there is no state
    if (codec2 != NULL)
        codec2_destroy(codec2);

    codec2 = NULL;
}

static void codec2Dmr_encode(int16_t *pcm, uint8_t *frame)
{
    // Out of memory at reset(): a frame whose CRC fails, silence for the peer
    if (codec2 == NULL) {
        memset(frame, 0x00, DMR_VOICE_FRAME_BYTES);
        frame[CODEC2_DMR_CRC_BYTE] = ~crc_itu8(frame, CODEC2_DMR_CRC_BYTE);
        return;
    }

    codec2_encode(codec2, frame, pcm);
    frame[CODEC2_DMR_CRC_BYTE] = crc_itu8(frame, CODEC2_DMR_CRC_BYTE);
}

static void codec2Dmr_decode(const uint8_t *frame, int16_t *pcm)
{
    uint8_t crc = crc_itu8(frame, CODEC2_DMR_CRC_BYTE);

    if ((codec2 == NULL) || (crc != frame[CODEC2_DMR_CRC_BYTE])) {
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
