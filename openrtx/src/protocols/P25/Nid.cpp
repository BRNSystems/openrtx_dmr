/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/P25/Nid.hpp"

using namespace P25;

/*
 * Generator polynomial of the (63,16) code, docs/specs/p25.md.
 */
static constexpr uint64_t GENERATOR = 06331141367235453ULL;
static constexpr uint8_t PARITY_BITS = 47;

static constexpr std::array<UnitId, 7> UNITS = {
    UnitId::VOICE_1,       UnitId::VOICE_2,  UnitId::HEADER,
    UnitId::TERMINATOR,    UnitId::TRUNKING, UnitId::PACKET,
    UnitId::TERMINATOR_LC,
};

Nid::Nid() : lastCode(0), lastUnit(UnitId::HEADER)
{
}

Nid::~Nid()
{
}

uint64_t Nid::encode(const uint16_t value)
{
    const uint64_t data = static_cast<uint64_t>(value) << PARITY_BITS;
    uint64_t rest = data;

    for (int bit = 62; bit >= PARITY_BITS; bit--) {
        if (((rest >> bit) & 1) != 0)
            rest ^= GENERATOR << (bit - PARITY_BITS);
    }

    // The parity bit: a table over the data unit IDs, the last two of its bits
    const uint64_t parity = (value ^ (value >> 1)) & 1;
    return ((data | rest) << 1) | parity;
}

bool Nid::decode(const uint64_t word)
{
    // As sent, or as the last one, before all there are
    const uint16_t sent = static_cast<uint16_t>(word >> 52);

    if (match(word, sent, MAX_ERRORS) || match(word, lastCode, MAX_ERRORS))
        return true;

    // In an order in which only one bit changes: codes add up
    uint64_t words[UNITS.size()];
    for (size_t i = 0; i < UNITS.size(); i++)
        words[i] = encode(static_cast<uint8_t>(UNITS[i]));

    uint16_t code = 0;
    for (uint16_t step = 1; step < ACCESS_CODES; step++) {
        const uint16_t change = step & -step;
        const uint64_t added = encode(change << 4);
        code ^= change;
        for (size_t i = 0; i < UNITS.size(); i++) {
            words[i] ^= added;
            if (__builtin_popcountll(words[i] ^ word) <= MAX_SEARCH_ERRORS) {
                lastCode = code;
                lastUnit = UNITS[i];
                return true;
            }
        }
    }

    return false;
}

uint16_t Nid::accessCode() const
{
    return lastCode;
}

UnitId Nid::unit() const
{
    return lastUnit;
}

bool Nid::match(const uint64_t word, const uint16_t code, const int errors)
{
    for (const UnitId unit : UNITS) {
        const uint16_t value = (code << 4) | static_cast<uint8_t>(unit);
        if (__builtin_popcountll(encode(value) ^ word) <= errors) {
            lastCode = code;
            lastUnit = unit;
            return true;
        }
    }

    return false;
}
