/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ima_adpcm.h"
#include <string.h>

#define CODE_SIGN 0x08 ///< Sign bit of a 4-bit code.
#define CODE_MAG 0x07  ///< Magnitude bits of a 4-bit code.
#define CODE_MASK 0x0F ///< A 4-bit code.

/*
 * Quantizer step sizes, 89 values, and the change of the step index for
 * each code magnitude: IMA "Recommended Practices for Enhancing Digital
 * Audio Compatibility in Multimedia Systems", rev. 3.00, 1992.
 */
static const int16_t stepSize[IMA_ADPCM_INDEX_MAX + 1] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,
    19,    21,    23,    25,    28,    31,    34,    37,    41,    45,
    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,
    337,   371,   408,   449,   494,   544,   598,   658,   724,   796,
    876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,
    5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767,
};

static const int8_t indexChange[CODE_MAG + 1] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
};

/*
 * Reconstruct a sample from its code and move the step index: the same in
 * the encoder and the decoder, so both follow the same predictor.
 */
static int16_t update(struct imaAdpcm *s, const uint8_t code)
{
    const int32_t step = stepSize[s->index];
    int32_t delta = step >> 3;

    if (code & 0x04)
        delta += step;
    if (code & 0x02)
        delta += step >> 1;
    if (code & 0x01)
        delta += step >> 2;

    int32_t value = s->predictor;
    value += (code & CODE_SIGN) ? -delta : delta;
    if (value > INT16_MAX)
        value = INT16_MAX;
    else if (value < INT16_MIN)
        value = INT16_MIN;
    s->predictor = (int16_t)value;

    int32_t index = (int32_t)s->index + indexChange[code & CODE_MAG];
    if (index < 0)
        index = 0;
    else if (index > IMA_ADPCM_INDEX_MAX)
        index = IMA_ADPCM_INDEX_MAX;
    s->index = (uint8_t)index;

    return s->predictor;
}

/*
 * The code nearest to the difference between a sample and the prediction,
 * found one bit at a time against the step, its half and its quarter.
 */
static uint8_t quantize(const struct imaAdpcm *s, const int16_t sample)
{
    int32_t diff = (int32_t)sample - s->predictor;
    int32_t step = stepSize[s->index];
    uint8_t code = 0;

    if (diff < 0) {
        code = CODE_SIGN;
        diff = -diff;
    }

    for (uint8_t bit = 0x04; bit != 0; bit >>= 1) {
        if (diff >= step) {
            code |= bit;
            diff -= step;
        }
        step >>= 1;
    }

    return code;
}

/*
 * Byte and nibble of sample n (1 or more) of a block: the earlier sample
 * of a byte in the low nibble.
 */
static size_t codeByte(const uint8_t n)
{
    return IMA_ADPCM_HEADER_BYTES + ((n - 1U) / 2U);
}

static bool codeHigh(const uint8_t n)
{
    return ((n - 1U) & 1U) != 0;
}

void imaAdpcm_encodeReset(struct imaAdpcm *s)
{
    memset(s, 0, sizeof(*s));
}

size_t imaAdpcm_encode(struct imaAdpcm *s, const int16_t *in, size_t count)
{
    size_t taken = 0;

    if (imaAdpcm_blockEnd(s))
        s->next = 0;

    while ((taken < count) && !imaAdpcm_blockEnd(s)) {
        const int16_t sample = in[taken++];

        if (s->next == 0) {
            s->predictor = sample;
            s->block[0] = (uint8_t)sample;
            s->block[1] = (uint8_t)((uint16_t)sample >> 8);
            s->block[2] = s->index;
            s->block[3] = 0;
        } else {
            const uint8_t code = quantize(s, sample);
            uint8_t *byte = &s->block[codeByte(s->next)];

            if (codeHigh(s->next))
                *byte |= (uint8_t)(code << 4);
            else
                *byte = code;
            update(s, code);
        }
        s->next++;
    }

    return taken;
}

size_t imaAdpcm_finish(struct imaAdpcm *s)
{
    const size_t samples = s->next;

    if ((samples == 0) || imaAdpcm_blockEnd(s))
        return 0;

    while (!imaAdpcm_blockEnd(s)) {
        const int16_t sample = s->predictor;
        imaAdpcm_encode(s, &sample, 1);
    }

    return samples;
}

void imaAdpcm_decodeReset(struct imaAdpcm *s)
{
    memset(s, 0, sizeof(*s));
    s->next = IMA_ADPCM_BLOCK_SAMPLES;
}

void imaAdpcm_load(struct imaAdpcm *s, const uint8_t *block)
{
    memcpy(s->block, block, IMA_ADPCM_BLOCK_BYTES);
    s->predictor = (int16_t)(block[0] | (block[1] << 8));
    s->index = (block[2] > IMA_ADPCM_INDEX_MAX) ? IMA_ADPCM_INDEX_MAX :
                                                  block[2];
    s->next = 0;
}

size_t imaAdpcm_decode(struct imaAdpcm *s, int16_t *out, size_t count)
{
    size_t done = 0;

    while ((done < count) && !imaAdpcm_blockEnd(s)) {
        if (s->next == 0) {
            out[done] = s->predictor;
        } else {
            const uint8_t byte = s->block[codeByte(s->next)];
            const uint8_t code = codeHigh(s->next) ? (byte >> 4) : byte;

            out[done] = update(s, code & CODE_MASK);
        }
        done++;
        s->next++;
    }

    return done;
}

bool imaAdpcm_blockEnd(const struct imaAdpcm *s)
{
    return s->next >= IMA_ADPCM_BLOCK_SAMPLES;
}
