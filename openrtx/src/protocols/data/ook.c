/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: Apache-2.0 AND GPL-3.0-or-later
 *
 * OOK timing encoder ported from brnQuan/app/ooksender.c by Bruno Rybarsky.
 */

#include "protocols/data/ook.h"

#include "core/utils.h"

#include <limits.h>
#include <string.h>

static const struct ook_rc_protocol rc_protocols[] = {
    { 350, { 1, 31 }, { 1, 3 }, { 3, 1 }, false },
    { 650, { 1, 10 }, { 1, 2 }, { 2, 1 }, false },
    { 100, { 30, 71 }, { 4, 11 }, { 9, 6 }, false },
    { 380, { 1, 6 }, { 1, 3 }, { 3, 1 }, false },
    { 500, { 6, 14 }, { 1, 2 }, { 2, 1 }, false },
    { 450, { 23, 1 }, { 1, 2 }, { 2, 1 }, true },
    { 150, { 2, 62 }, { 1, 6 }, { 6, 1 }, false },
};

const struct ook_rc_protocol *ook_rcProtocol(const uint8_t number)
{
    if ((number == 0U) || (number > ARRAY_SIZE(rc_protocols)))
        return NULL;

    return &rc_protocols[number - 1U];
}

// Shifting a uint32_t by 32 or more is undefined, so callers bound bits first
static bool code_fits(const uint32_t code, const uint8_t bits)
{
    return bits == OOK_MAX_BITS || (code >> bits) == 0U;
}

bool ook_validate(const enum ook_protocol protocol, const uint32_t code,
                  const uint8_t argument, const uint8_t extra,
                  const uint32_t pulse_us, const uint32_t repeats)
{
    if (protocol >= OOK_PROTOCOL_COUNT || pulse_us < OOK_PULSE_MIN_US
        || pulse_us > OOK_PULSE_MAX_US || repeats == 0U)
        return false;

    switch (protocol) {
        case OOK_PROTOCOL_PT2262:
            if (argument == 0U || argument > OOK_PT2262_MAX_TRITS
                || !code_fits(code, (uint8_t)(2U * argument)))
                return false;
            for (uint8_t i = 0; i < argument; i++)
                if (((code >> (2U * i)) & 3U) == 3U)
                    return false;
            return true;
        case OOK_PROTOCOL_EV1527:
            return code_fits(code, 20U) && argument <= 15U;
        case OOK_PROTOCOL_RCSWITCH:
            return argument > 0U && argument <= OOK_MAX_BITS
                && code_fits(code, argument) && extra >= 1U
                && extra <= ARRAY_SIZE(rc_protocols);
        case OOK_PROTOCOL_INTERTECHNO:
            return code_fits(code, 26U) && argument <= 15U && extra <= 1U;
        case OOK_PROTOCOL_MANCHESTER:
            return argument > 0U && argument <= OOK_MAX_BITS
                && code_fits(code, argument);
        case OOK_PROTOCOL_COUNT:
            return false;
    }

    return false;
}

static size_t frame_pulse_count(const enum ook_protocol protocol,
                                const uint8_t argument)
{
    switch (protocol) {
        case OOK_PROTOCOL_PT2262:
            return 4U * argument + 2U;
        case OOK_PROTOCOL_EV1527:
            return 50U;
        case OOK_PROTOCOL_RCSWITCH:
            return 2U * argument + 2U;
        case OOK_PROTOCOL_INTERTECHNO:
            return 132U;
        case OOK_PROTOCOL_MANCHESTER:
            return 2U * argument + 1U;
        case OOK_PROTOCOL_COUNT:
            return 0U;
    }

    return 0U;
}

static void append_level(struct ook_pulse *output, size_t *index,
                         const bool carrier_on, const uint32_t duration_us)
{
    output[*index].carrier_on = carrier_on;
    output[*index].duration_us = duration_us;
    (*index)++;
}

static void append_pair(struct ook_pulse *output, size_t *index,
                        const uint8_t ratio[2], const uint32_t pulse_us,
                        const bool inverted)
{
    append_level(output, index, !inverted, ratio[0] * pulse_us);
    append_level(output, index, inverted, ratio[1] * pulse_us);
}

static void append_rc_bits(struct ook_pulse *output, size_t *index,
                           const struct ook_rc_protocol *protocol,
                           const uint32_t code, const uint8_t bits,
                           const uint32_t pulse_us)
{
    for (uint8_t bit = bits; bit > 0U; bit--) {
        const uint8_t *ratio = ((code >> (bit - 1U)) & 1U) != 0U ?
                                   protocol->one :
                                   protocol->zero;
        append_pair(output, index, ratio, pulse_us, protocol->inverted);
    }

    append_pair(output, index, protocol->sync, pulse_us, protocol->inverted);
}

static void append_frame(struct ook_pulse *output, size_t *index,
                         const enum ook_protocol protocol, const uint32_t code,
                         const uint8_t argument, const uint8_t extra,
                         const uint32_t pulse_us)
{
    static const uint8_t it_short[2] = { 1, 1 };
    static const uint8_t it_long[2] = { 1, 5 };
    static const uint8_t it_start[2] = { 1, 10 };
    static const uint8_t it_end[2] = { 1, 40 };
    const struct ook_rc_protocol *protocol_one = &rc_protocols[0];

    switch (protocol) {
        case OOK_PROTOCOL_PT2262:
            for (uint8_t trit = argument; trit > 0U; trit--) {
                const uint32_t value = (code >> (2U * (trit - 1U))) & 3U;
                append_pair(output, index,
                            value == 1U ? protocol_one->one :
                                          protocol_one->zero,
                            pulse_us, false);
                append_pair(output, index,
                            value == 0U ? protocol_one->zero :
                                          protocol_one->one,
                            pulse_us, false);
            }
            append_pair(output, index, protocol_one->sync, pulse_us, false);
            break;
        case OOK_PROTOCOL_EV1527:
            append_rc_bits(output, index, protocol_one,
                           (code << 4) | (argument & 0x0FU), 24U, pulse_us);
            break;
        case OOK_PROTOCOL_RCSWITCH:
            append_rc_bits(output, index, &rc_protocols[extra - 1U], code,
                           argument, pulse_us);
            break;
        case OOK_PROTOCOL_INTERTECHNO: {
            const uint32_t word = (code << 6) | ((extra & 1U) << 4)
                                | (argument & 0x0FU);
            append_pair(output, index, it_start, pulse_us, false);
            for (uint8_t bit = 32U; bit > 0U; bit--) {
                const bool one = ((word >> (bit - 1U)) & 1U) != 0U;
                append_pair(output, index, one ? it_long : it_short, pulse_us,
                            false);
                append_pair(output, index, one ? it_short : it_long, pulse_us,
                            false);
            }
            append_pair(output, index, it_end, pulse_us, false);
            break;
        }
        case OOK_PROTOCOL_MANCHESTER:
            for (uint8_t bit = argument; bit > 0U; bit--) {
                const bool one = ((code >> (bit - 1U)) & 1U) != 0U;
                append_level(output, index, one, pulse_us);
                append_level(output, index, !one, pulse_us);
            }
            append_level(output, index, false, 20U * pulse_us);
            break;
        case OOK_PROTOCOL_COUNT:
            break;
    }
}

void ook_tritsToString(char *buf, const size_t size, const uint32_t code,
                       const uint8_t count)
{
    static const char TRIT_CHARS[] = { '0', '1', 'F', '?' };
    size_t i = 0;
    for (; (i < count) && (i + 1U < size); i++)
        buf[i] = TRIT_CHARS[(code >> (2U * (count - 1U - i))) & 3U];
    if (size > 0U)
        buf[i] = '\0';
}

uint8_t ook_parseTrits(const char *text, uint32_t *code)
{
    const size_t length = strlen(text);
    if ((length == 0U) || (length > OOK_PT2262_MAX_TRITS))
        return 0U;

    uint32_t value = 0U;
    for (size_t i = 0; i < length; i++) {
        if ((text[i] < '0') || (text[i] > '2'))
            return 0U;
        value = (value << 2) | (uint32_t)(text[i] - '0');
    }

    *code = value;
    return (uint8_t)length;
}

bool ook_encode(const enum ook_protocol protocol, const uint32_t code,
                const uint8_t argument, const uint8_t extra,
                const uint32_t pulse_us, const uint32_t repeats,
                struct ook_pulse *output, const size_t capacity, size_t *count)
{
    if (count != NULL)
        *count = 0U;
    if (count == NULL || output == NULL
        || !ook_validate(protocol, code, argument, extra, pulse_us, repeats))
        return false;

    const size_t frame_count = frame_pulse_count(protocol, argument);
    if (frame_count == 0U || repeats > SIZE_MAX / frame_count)
        return false;

    const size_t required = frame_count * repeats;
    if (capacity < required)
        return false;

    size_t index = 0U;
    for (uint32_t repeat = 0; repeat < repeats; repeat++)
        append_frame(output, &index, protocol, code, argument, extra, pulse_us);

    *count = index;
    return true;
}