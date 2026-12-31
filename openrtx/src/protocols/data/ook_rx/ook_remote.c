/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdlib.h>

#include "protocols/data/ook.h"
#include "protocols/data/ook_decoders.h"

/*
 * Fixed codes that OOK mode also sends: the waveforms of
 * ook_rcProtocol(). Code 1 with 24 bits is that of the encoder chips
 * Princeton PT2262 (data sheet: 12 trits of two pulses each) and Silvan
 * EV1527 (data sheet: 20 bits of address, 4 of keys). Door and motion
 * contacts, bells and sockets are mostly built with these. The chips cannot
 * be told apart: a frame that PT2262 can send is given as one.
 */

#define BITS_MIN 8
#define EV1527_BITS 24
#define CODES 7
#define SHORT_SYNC 10   ///< Units of a pause that bits can come near to.
#define SPREAD_SHARE 13 ///< Of a bit: between 1:2 and 1:3 there is a 6th.
#define SPARE_US 20     ///< Error of a bit that tells no waveforms apart.

/**
 * Where the parts of a frame are in the train.
 */
struct layout {
    const int16_t *bits; ///< First time of the first bit.
    size_t count;        ///< Number of bits.
    uint32_t period;     ///< Mean length of a bit, us.
};

/**
 * A frame read as one of the waveforms.
 */
struct reading {
    struct layout frame; ///< Where it is.
    uint32_t unit;       ///< Pulse, us.
    uint32_t code;       ///< The bits.
    uint32_t error;      ///< All times together are off by this, us.
};

/*
 * Find the frame between the last two sync pauses. All bits have the same
 * length.
 */
static bool findFrame(const struct ookTrain *train, const bool inverted,
                      struct layout *frame)
{
    const int16_t *t = train->times;
    // After the bits: a sync mark and the pause, inverted only the pause
    const size_t tail = inverted ? 1U : 2U;
    size_t first = train->count - tail;

    while ((first > 0) && (t[first - 1U] > -OOK_TRAIN_END_US))
        first--;
    // No sync pause before it
    if (first == 0)
        return false;
    // Inverted, the mark of the sync comes after its pause
    if (inverted)
        first++;
    if ((first + tail) >= train->count)
        return false;

    const size_t times = train->count - tail - first;
    if (((times % 2U) != 0) || (times < (2U * BITS_MIN))
        || (times > (2U * OOK_MAX_BITS)))
        return false;

    uint32_t sum = 0;
    for (size_t i = 0; i < times; i++)
        sum += abs(t[first + i]);

    frame->bits = &t[first];
    frame->count = times / 2U;
    frame->period = sum / frame->count;
    return true;
}

/*
 * Whether the two lengths of the first times are as far apart as those of
 * the waveform, by the length of a bit. Off the frequency the reader makes
 * all marks longer or shorter by the same time, which does not count here.
 */
static bool spreadFits(const struct layout *frame,
                       const struct ook_rc_protocol *p, const uint32_t code)
{
    int32_t sum[2] = { 0, 0 };
    int32_t count[2] = { 0, 0 };

    for (size_t i = 0; i < frame->count; i++) {
        const uint32_t bit = (code >> (frame->count - 1U - i)) & 1U;
        sum[bit] += abs(frame->bits[2U * i]);
        count[bit]++;
    }
    // All the same: a piece of something else between two long pauses
    if ((count[0] == 0) || (count[1] == 0))
        return false;

    const int32_t spread = (sum[1] / count[1]) - (sum[0] / count[0]);
    const int32_t expected = (int32_t)frame->period
                           * ((int32_t)p->one[0] - (int32_t)p->zero[0])
                           / (int32_t)(p->zero[0] + p->zero[1]);
    return abs(spread - expected) <= (int32_t)(frame->period / SPREAD_SHARE);
}

/*
 * Read the bits as those of a waveform. error is how far the times are off
 * in all: some waveforms are much alike, the nearest is the one.
 */
static bool readFrame(const struct layout *frame,
                      const struct ook_rc_protocol *p, const uint32_t unit,
                      uint32_t *code, uint32_t *error)
{
    const uint32_t cut = unit * (p->zero[0] + p->one[0]) / 2U;

    *code = 0;
    *error = 0;
    for (size_t i = 0; i < frame->count; i++) {
        const int16_t *t = &frame->bits[2U * i];
        const bool one = ((uint32_t)abs(t[0]) > cut)
                      == (p->one[0] > p->zero[0]);
        const uint8_t *units = one ? p->one : p->zero;

        for (size_t k = 0; k < 2U; k++) {
            const int32_t expected = (int32_t)(unit * units[k]);
            if (!ookTime_near(t[k], expected))
                return false;
            *error += abs(abs(t[k]) - expected);
        }
        *code = (*code << 1) | (one ? 1U : 0U);
    }

    return spreadFits(frame, p, *code);
}

/*
 * The pause before the frame tells codes with the same bits apart.
 */
static bool syncFits(const struct ookTrain *train, const struct layout *frame,
                     const struct ook_rc_protocol *p, const uint32_t unit)
{
    const uint32_t pause = p->sync[p->inverted ? 0 : 1] * unit;
    const uint32_t mark = p->sync[p->inverted ? 1 : 0] * unit;
    const int16_t *end = &train->times[train->count - 1U];
    const int16_t *before = &frame->bits[p->inverted ? -2 : -1];
    const int16_t syncMark = p->inverted ? frame->bits[-1] : end[-1];

    // Noise after the frame that looks like the mark of one more bit
    if ((uint32_t)syncMark < (mark * 7U / 10U))
        return false;

    // A short one looks like bits with a mark missing: both have to fit
    if ((p->sync[p->inverted ? 0 : 1] < SHORT_SYNC)
        && !ookTime_near(end[0], pause))
        return false;

    // Long ones are cut at the largest time
    const uint32_t shown = (pause > 31000U) ? 31000U : pause;
    return ookTime_near(before[0], shown) && ookTime_near(syncMark, mark)
        && ((uint32_t)-end[0] >= (shown * 7U / 10U));
}

/*
 * PT2262 sends each trit as two bits: 00, 11, and 01 for an open pin.
 */
static bool toTrits(const uint32_t code, uint32_t *trits)
{
    *trits = 0;
    for (int shift = EV1527_BITS - 2; shift >= 0; shift -= 2) {
        const uint32_t pair = (code >> shift) & 3U;
        if (pair == 2U)
            return false;
        *trits = (*trits << 2) | ((pair == 3U) ? 1U : (pair << 1));
    }

    return true;
}

static void fill(struct ookMessage *m, const uint8_t number,
                 const uint32_t code, const size_t bits, const uint32_t unit)
{
    uint32_t trits;

    m->kind = OOK_KIND_REMOTE;
    m->pulse_us = (uint16_t)unit;

    if ((number != 1U) || (bits != EV1527_BITS)) {
        m->protocol = OOK_PROTOCOL_RCSWITCH;
        m->id = code;
        m->argument = (uint8_t)bits;
        m->extra = number;
    } else if (toTrits(code, &trits)) {
        m->protocol = OOK_PROTOCOL_PT2262;
        m->id = trits;
        m->argument = OOK_PT2262_MAX_TRITS;
    } else {
        m->protocol = OOK_PROTOCOL_EV1527;
        m->id = code >> 4;
        m->argument = code & 0x0FU;
    }
}

/*
 * Read the frame as one of a waveform; its pause is not looked at.
 */
static bool tryCode(const struct ookTrain *train, const uint8_t number,
                    struct reading *r)
{
    const struct ook_rc_protocol *p = ook_rcProtocol(number);

    if (!findFrame(train, p->inverted, &r->frame))
        return false;

    const uint32_t units = p->zero[0] + p->zero[1];
    r->unit = (r->frame.period + (units / 2U)) / units;

    return (r->unit >= OOK_PULSE_MIN_US) && (r->unit <= OOK_PULSE_MAX_US)
        && readFrame(&r->frame, p, r->unit, &r->code, &r->error);
}

bool ookRemote_decode(const struct ookTrain *train, struct ookMessage *m)
{
    struct reading r;
    uint32_t least = UINT32_MAX;

    for (uint8_t number = 1; number <= CODES; number++)
        if (tryCode(train, number, &r) && (r.error < least))
            least = r.error;

    // The nearest one, unless its pause does not fit
    for (uint8_t number = 1; number <= CODES; number++) {
        if (tryCode(train, number, &r)
            && (r.error <= (least + (r.frame.count * SPARE_US)))
            && syncFits(train, &r.frame, ook_rcProtocol(number), r.unit)) {
            fill(m, number, r.code, r.frame.count, r.unit);
            return true;
        }
    }

    return false;
}
