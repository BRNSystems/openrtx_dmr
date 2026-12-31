/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/P25/CallDecoder.hpp"

using namespace P25;

/*
 * The 24 groups of ten bits between the voice frames, four in a row: six of
 * the word and four of a Hamming code. Bits of a voice unit, status symbols
 * not counted.
 */
static constexpr size_t GROUPS_AT = 400;
static constexpr size_t GROUPS_STEP = 184;
static constexpr size_t GROUPS_IN_ROW = 4;
static constexpr size_t GROUP_BITS = 10;
static constexpr size_t GROUP_DATA = 6;

/*
 * Algorithm and key follow the 72 bits of the message indicator.
 */
static constexpr size_t ENCRYPTION_GROUP = 12;
static constexpr size_t ENCRYPTION_BITS = 24;

/*
 * Link control formats and manufacturers of the standard call.
 */
static constexpr uint8_t FORMAT_GROUP = 0x00;
static constexpr uint8_t FORMAT_INDIVIDUAL = 0x03;
static constexpr uint8_t MAX_STANDARD_MAKER = 0x01;

/*
 * Soft value of a bit, a one positive: the sign of the symbol, then whether
 * it is an outer one.
 */
static int softBit(const softUnit_t &unit, const size_t bit)
{
    const int symbol = unit[bit / 2];

    if ((bit % 2) == 0)
        return -symbol;
    return ((symbol < 0) ? -symbol : symbol) - (2 * SOFT_UNIT);
}

CallDecoder::CallDecoder()
{
    reset();
}

CallDecoder::~CallDecoder()
{
}

void CallDecoder::reset()
{
    control = {};
    encryption = {};
    current = {};
}

CallDecoder::Event CallDecoder::take(const UnitId id, const uint16_t accessCode,
                                     const softUnit_t &unit)
{
    switch (id) {
        case UnitId::HEADER:
            reset();
            break;
        case UnitId::VOICE_1:
            if (add(control, unit, 0, CONTROL_BITS))
                readControl();
            break;
        case UnitId::VOICE_2:
            if (add(encryption, unit, ENCRYPTION_GROUP, ENCRYPTION_BITS))
                readEncryption();
            break;
        case UnitId::TERMINATOR:
        case UnitId::TERMINATOR_LC:
            return Event::END;
        default:
            return Event::NONE;
    }

    current.accessCode = accessCode;
    return Event::CALL;
}

const Call &CallDecoder::call() const
{
    return current;
}

bool CallDecoder::add(Word &word, const softUnit_t &unit, const size_t first,
                      const size_t bits)
{
    std::array<int8_t, CONTROL_BITS> soft;
    size_t different = 0;

    for (size_t i = 0; i < bits; i++) {
        const size_t group = first + (i / GROUP_DATA);
        const size_t bit = GROUPS_AT + (GROUPS_STEP * (group / GROUPS_IN_ROW))
                         + (GROUP_BITS * (group % GROUPS_IN_ROW))
                         + (i % GROUP_DATA);
        soft[i] = softBit(unit, bit);
        if ((soft[i] > 0) != (word.sum[i] > 0))
            different++;
    }

    // Another word, not this one with errors
    if (different > (bits / 4))
        word.sum.fill(0);

    std::array<uint8_t, CONTROL_BITS / 8> bytes = {};
    for (size_t i = 0; i < bits; i++) {
        word.sum[i] += soft[i] - (word.sum[i] / 4);
        if (word.sum[i] > 0)
            bytes[i / 8] |= 0x80 >> (i % 8);
    }

    const bool same = word.seen && (bytes == word.bytes);
    word.bytes = bytes;
    word.seen = true;
    return same;
}

void CallDecoder::readControl()
{
    const std::array<uint8_t, CONTROL_BITS / 8> &w = control.bytes;

    if (w[1] > MAX_STANDARD_MAKER)
        return;

    switch (w[0]) {
        case FORMAT_GROUP:
            current.emergency = ((w[2] & 0x80) != 0);
            current.individual = false;
            current.destination = (w[4] << 8) | w[5];
            break;
        case FORMAT_INDIVIDUAL:
            current.emergency = false;
            current.individual = true;
            current.destination = (w[3] << 16) | (w[4] << 8) | w[5];
            break;
        default:
            return;
    }

    current.source = (w[6] << 16) | (w[7] << 8) | w[8];
}

void CallDecoder::readEncryption()
{
    current.algorithm = encryption.bytes[0];
    current.key = (encryption.bytes[1] << 8) | encryption.bytes[2];
}
