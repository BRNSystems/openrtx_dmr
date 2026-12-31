/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ax25.h"

#include <math.h>
#include <string.h>

#include "protocols/data/fx25.h"
#include "protocols/data/il2p.h"

#define AX25_MARK_HZ 1200U
#define AX25_SPACE_HZ 2200U
#define AX25_BAUD 1200U
#define AX25_SAMPLES_PER_BIT 20U
#define AX25_PI 3.14159265358979323846
#define AX25_SIGNAL_FLOOR 1000.0f
/*
 * The two tones do not arrive equally strong: flat transmitters behind the
 * de-emphasis of a receiver have the space tone some 7 dB weaker (measured on
 * the MD-UV390), those with pre-emphasis on a flat receiver 5 dB stronger. A
 * first difference raises the space tone. Half of the phases take a little of
 * it and the others much, so that one of them reads either.
 */
#define AX25_DIFFERENCE_WEAK 0.2f
#define AX25_DIFFERENCE_STRONG 0.9f
#define AX25_FLAG_BITS 8U
#define AX25_FLAG 0x7EU
#define IL2P_SYNC_MASK 0xFFFFFFU

/** Where a frame goes, as ax25_afsk_decoder_process() got it. */
struct result {
    struct ax25_address *destination;
    struct ax25_address *source;
    struct ax25_path *path;
    uint8_t *information;
    size_t information_capacity;
    size_t *information_length;
    bool filled; ///< A frame was read, a call returns only one.
};

static float goertzel_power(const float q1, const float q2,
                            const float coefficient)
{
    return q1 * q1 + q2 * q2 - coefficient * q1 * q2;
}

/*
 * Copy bits of the buffer to the start of the decoder's work buffer.
 */
static void take_bits(struct ax25_afsk_decoder *decoder,
                      const struct ax25_afsk_phase *phase, const size_t first,
                      const size_t count)
{
    memset(decoder->work, 0, sizeof(decoder->work));
    for (size_t bit = 0U; bit < count; bit++) {
        const size_t source = first + bit;
        if ((phase->bits[source >> 3] & (1U << (source & 7U))) != 0U)
            decoder->work[bit >> 3] |= (uint8_t)(1U << (bit & 7U));
    }
}

/*
 * As take_bits(), but the tones: highest bit first and the NRZI undone, for
 * which the tone before is needed.
 */
static void take_tones(struct ax25_afsk_decoder *decoder,
                       const struct ax25_afsk_phase *phase, const size_t first,
                       const size_t count)
{
    bool tone = phase->block_tone;

    memset(decoder->work, 0, sizeof(decoder->work));
    for (size_t bit = 0U; bit < count; bit++) {
        const size_t source = first + bit;
        if ((phase->bits[source >> 3] & (1U << (source & 7U))) == 0U)
            tone = !tone;
        if (tone)
            decoder->work[bit >> 3] |= (uint8_t)(0x80U >> (bit & 7U));
    }
}

/*
 * Whether the last frame read ended after the first of the last bits
 * received: another sampling point, or the inside of the same block.
 */
static bool read_since(const struct ax25_afsk_decoder *decoder,
                       const size_t bits)
{
    const uint32_t start = decoder->sample_position
                         - (uint32_t)(bits * AX25_SAMPLES_PER_BIT);

    return decoder->have_last
        && ((int32_t)(decoder->last_position - start) >= 0);
}

/*
 * Hand out the frame in the decoder's body buffer.
 */
static void deliver(struct ax25_afsk_decoder *decoder, const size_t length,
                    struct result *result)
{
    if (result->filled
        || !ax25_parse_ui(decoder->body, length, result->destination,
                          result->source, result->path, result->information,
                          result->information_capacity,
                          result->information_length))
        return;

    decoder->last_position = decoder->sample_position;
    decoder->have_last = true;
    result->filled = true;
}

/*
 * A flag was received: try what lies between it and the flag before.
 */
static void decode_flag_frame(struct ax25_afsk_decoder *decoder,
                              struct ax25_afsk_phase *phase,
                              struct result *result)
{
    const uint16_t flagStart = (uint16_t)(phase->bit_count - AX25_FLAG_BITS);
    const size_t frameBits = phase->bit_count - phase->previous_flag;

    // The flags may be those of the frames before and after
    if (phase->have_flag
        && (flagStart > (phase->previous_flag + AX25_FLAG_BITS))
        && !read_since(decoder, frameBits - (2U * AX25_FLAG_BITS))) {
        take_bits(decoder, phase, phase->previous_flag, frameBits);
        const size_t length = ax25_unpack(decoder->work, sizeof(decoder->work),
                                          frameBits, decoder->body,
                                          sizeof(decoder->body));
        if (length != 0U)
            deliver(decoder, length, result);
    }

    phase->previous_flag = flagStart;
    phase->have_flag = true;
}

/*
 * The first frame in a corrected FX.25 block, which flags fill to its end.
 */
static void decode_fx25(struct ax25_afsk_decoder *decoder,
                        const struct ax25_afsk_phase *phase,
                        struct result *result)
{
    // Read already without the correction, or from another sampling point
    if (read_since(decoder, phase->block_bits))
        return;

    take_bits(decoder, phase, phase->block_start, phase->block_bits);
    const int bytes = fx25_decode(phase->block_format, decoder->work);
    if (bytes < 0)
        return;

    uint8_t rolling = 0U;
    for (size_t bit = 0U; bit < ((size_t)bytes * 8U); bit++) {
        const bool value = (decoder->work[bit >> 3] & (1U << (bit & 7U))) != 0U;
        rolling = (uint8_t)((rolling >> 1) | (value ? 0x80U : 0U));
        if ((rolling != AX25_FLAG) || (bit < (2U * AX25_FLAG_BITS)))
            continue;

        const size_t length = ax25_unpack(decoder->work, sizeof(decoder->work),
                                          bit + 1U, decoder->body,
                                          sizeof(decoder->body));
        if (length != 0U)
            deliver(decoder, length, result);
        return;
    }
}

/*
 * The header of an IL2P packet says how much follows; then the packet.
 */
static void decode_il2p(struct ax25_afsk_decoder *decoder,
                        struct ax25_afsk_phase *phase, struct result *result)
{
    const size_t bits = phase->block_bits;
    phase->block_bits = 0U;
    if (read_since(decoder, bits))
        return;

    take_tones(decoder, phase, phase->block_start, bits);
    if (bits == (IL2P_HEADER_BYTES * 8U)) {
        const int length = il2p_packetLength(decoder->work);
        if (length > 0)
            phase->block_bits = (uint16_t)(length * 8);
        return;
    }

    const int length = il2p_decode(decoder->work, bits / 8U, decoder->body,
                                   sizeof(decoder->body));
    if (length > 0)
        deliver(decoder, (size_t)length, result);
}

/*
 * Look for the start of a block, or its end once one was found.
 */
static void update_block(struct ax25_afsk_decoder *decoder,
                         struct ax25_afsk_phase *phase, const bool mark,
                         struct result *result)
{
    if (phase->block_bits != 0U) {
        if ((phase->bit_count - phase->block_start) < phase->block_bits)
            return;
        if (phase->block_format == AX25_BLOCK_IL2P) {
            decode_il2p(decoder, phase, result);
        } else {
            decode_fx25(decoder, phase, result);
            phase->block_bits = 0U;
        }
        return;
    }

    const uint32_t wrong = (phase->last_tones ^ IL2P_SYNC) & IL2P_SYNC_MASK;
    const int format = fx25_findTag(phase->last_bits);
    if (format >= 0) {
        phase->block_format = (int8_t)format;
        phase->block_bits = (uint16_t)(fx25_blockLength(format) * 8U);
    } else if ((wrong & (wrong - 1U)) == 0U) {
        // At most one wrong bit, as the specification has it
        phase->block_format = AX25_BLOCK_IL2P;
        phase->block_bits = IL2P_HEADER_BYTES * 8U;
        phase->block_tone = mark;
    }
    phase->block_start = phase->bit_count;
}

/*
 * The buffer is full: drop what no frame or block begun needs.
 */
static void make_room(struct ax25_afsk_phase *phase)
{
    size_t keep = phase->bit_count;
    if (phase->have_flag)
        keep = phase->previous_flag;
    if ((phase->block_bits != 0U) && (phase->block_start < keep))
        keep = phase->block_start;

    // Longer than any frame: that flag was noise. A block is always shorter
    // than three quarters of the buffer.
    if (keep < (AX25_AFSK_MAX_FRAME_BITS / 4U)) {
        if (phase->block_bits != 0U)
            keep = phase->block_start;
        else
            keep = phase->bit_count;
        phase->have_flag = false;
    }

    const uint16_t dropped = (uint16_t)(keep & ~(size_t)7U);
    memmove(phase->bits, &phase->bits[dropped / 8U],
            sizeof(phase->bits) - (dropped / 8U));
    phase->bit_count -= dropped;
    phase->previous_flag -= dropped;
    phase->block_start -= dropped;
}

static void append_bit(struct ax25_afsk_decoder *decoder,
                       struct ax25_afsk_phase *phase, const bool bit,
                       const bool mark, struct result *result)
{
    if (phase->bit_count >= AX25_AFSK_MAX_FRAME_BITS)
        make_room(phase);

    const uint16_t position = phase->bit_count++;
    if (bit)
        phase->bits[position >> 3] |= (uint8_t)(1U << (position & 7U));
    else
        phase->bits[position >> 3] &= (uint8_t)~(1U << (position & 7U));

    phase->last_bits = (phase->last_bits >> 1)
                     | (bit ? ((uint64_t)1U << 63) : 0U);
    phase->last_tones = (phase->last_tones << 1) | (mark ? 1U : 0U);

    update_block(decoder, phase, mark, result);

    if (phase->rolling_count < AX25_FLAG_BITS)
        phase->rolling_count++;
    if ((phase->rolling_count == AX25_FLAG_BITS)
        && ((phase->last_bits >> 56) == AX25_FLAG))
        decode_flag_frame(decoder, phase, result);
}

static void process_window(struct ax25_afsk_decoder *decoder,
                           struct ax25_afsk_phase *phase, struct result *result)
{
    const float markPower = goertzel_power(phase->mark_q1, phase->mark_q2,
                                           decoder->mark_coefficient);
    const float spacePower = goertzel_power(phase->space_q1, phase->space_q2,
                                            decoder->space_coefficient);
    phase->mark_q1 = 0.0f;
    phase->mark_q2 = 0.0f;
    phase->space_q1 = 0.0f;
    phase->space_q2 = 0.0f;
    phase->sample_count = 0U;

    // Only silence is left out: a bit that is missing moves the rest
    if ((phase->block_bits == 0U)
        && ((markPower + spacePower) < AX25_SIGNAL_FLOOR))
        return;

    const bool mark = markPower > spacePower;
    const bool bit = mark == phase->previous_mark;
    phase->previous_mark = mark;
    append_bit(decoder, phase, bit, mark, result);
}

bool ax25_afsk_decoder_init(struct ax25_afsk_decoder *decoder,
                            const uint32_t sample_rate)
{
    if ((decoder == NULL) || (sample_rate != 24000U))
        return false;

    memset(decoder, 0, sizeof(*decoder));
    decoder->sample_rate = sample_rate;
    decoder->mark_coefficient =
        2.0f * cosf((float)(2.0 * AX25_PI * AX25_MARK_HZ / sample_rate));
    decoder->space_coefficient =
        2.0f * cosf((float)(2.0 * AX25_PI * AX25_SPACE_HZ / sample_rate));
    for (size_t i = 0U; i < AX25_AFSK_PHASE_COUNT; i++)
        decoder->phases[i].previous_mark = true;
    return true;
}

bool ax25_afsk_decoder_process(
    struct ax25_afsk_decoder *decoder, const int16_t *samples,
    const size_t sample_count, struct ax25_address *destination,
    struct ax25_address *source, struct ax25_path *path, uint8_t *information,
    const size_t information_capacity, size_t *information_length)
{
    if ((information_length != NULL) && (information_capacity > 0U))
        *information_length = 0U;
    if ((decoder == NULL) || (samples == NULL) || (destination == NULL)
        || (source == NULL) || (information == NULL)
        || (information_length == NULL))
        return false;

    struct result result = {
        .destination = destination,
        .source = source,
        .path = path,
        .information = information,
        .information_capacity = information_capacity,
        .information_length = information_length,
    };

    for (size_t sample = 0U; sample < sample_count; sample++) {
        const uint32_t position = decoder->sample_position++;
        const float audio = (float)dsp_dcBlockFilter(&decoder->dc,
                                                     samples[sample]);
        const float inputs[] = {
            audio - (AX25_DIFFERENCE_WEAK * decoder->last_audio),
            audio - (AX25_DIFFERENCE_STRONG * decoder->last_audio),
        };
        decoder->last_audio = audio;
        for (size_t phaseIndex = 0U; phaseIndex < AX25_AFSK_PHASE_COUNT;
             phaseIndex++) {
            if (position < phaseIndex)
                continue;

            struct ax25_afsk_phase *phase = &decoder->phases[phaseIndex];
            const float input = inputs[phaseIndex % 2U];
            const float markQ0 = input
                               + decoder->mark_coefficient * phase->mark_q1
                               - phase->mark_q2;
            phase->mark_q2 = phase->mark_q1;
            phase->mark_q1 = markQ0;
            const float spaceQ0 = input
                                + decoder->space_coefficient * phase->space_q1
                                - phase->space_q2;
            phase->space_q2 = phase->space_q1;
            phase->space_q1 = spaceQ0;
            if (++phase->sample_count == AX25_SAMPLES_PER_BIT)
                process_window(decoder, phase, &result);
        }
    }

    return result.filled;
}
