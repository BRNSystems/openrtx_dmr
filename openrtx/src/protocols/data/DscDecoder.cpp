/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/DscDecoder.hpp"

#include <cerrno>

DscDecoder::DscDecoder(const bool dsc, const bool atis)
    : slicer(MARK_HZ, SPACE_HZ, BIT_SAMPLES, WINDOW)
    , last{}
    , quiet(AGAIN)
    , lastHash(0)
    , shift(0)
    , place(0)
    , recentPos(0)
    , bits(0)
    , bad(0)
    , receiving(false)
    , dscOn(dsc)
    , atisOn(atis)
{
    recent.fill(DSC_SYMBOL_BAD);
}

DscDecoder::~DscDecoder()
{
}

void DscDecoder::store(const size_t at, const uint8_t symbol)
{
    // First and second copies take turns, the second one SPREAD later
    if (((at % 2) == 0) && (at >= DATA_START)) {
        const size_t index = (at - DATA_START) / 2;
        if (index < first.size())
            first[index] = symbol;
    } else if (((at % 2) == 1) && (at >= (DATA_START + SPREAD))) {
        const size_t index = (at - DATA_START - SPREAD) / 2;
        if (index < second.size())
            second[index] = symbol;
    }
}

bool DscDecoder::findPhasing()
{
    // recentPos is the oldest one, right after the newest
    const uint8_t newest = recent[(recentPos + RECENT - 1) % RECENT];
    if ((newest < PHASING_SECOND) || (newest >= (PHASING_SECOND + 8)))
        return false;

    // Symbols 111 to 104 come at the odd places 1 to 15
    const size_t at = PHASING_SYMBOLS - 1 - (2 * (newest - PHASING_SECOND));
    size_t right = 0;
    for (size_t i = 0; i <= at; i++) {
        const size_t back = ((at - i) * DSC_SYMBOL_BITS) + 1;
        const uint8_t symbol = recent[(recentPos + RECENT - back) % RECENT];
        uint8_t wanted = PHASING_FIRST;
        if ((i % 2) == 1)
            wanted = PHASING_SECOND + ((PHASING_SYMBOLS - 1 - i) / 2);
        else if (i >= DATA_START)
            continue;
        if (symbol == wanted)
            right++;
    }
    if (right < PHASING_ENOUGH)
        return false;

    first.fill(DSC_SYMBOL_BAD);
    second.fill(DSC_SYMBOL_BAD);
    for (size_t i = DATA_START; i <= at; i++) {
        const size_t back = ((at - i) * DSC_SYMBOL_BITS) + 1;
        store(i, recent[(recentPos + RECENT - back) % RECENT]);
    }
    place = at + 1;
    return true;
}

bool DscDecoder::finish(const size_t count)
{
    std::array<uint8_t, DSC_CALL_MAX> symbols;
    struct dscCall found;

    const int length = dsc_assemble(first.data(), second.data(), count,
                                    symbols.data());
    if (length == -EAGAIN)
        return false;

    receiving = false;
    if ((length < 0) || (dsc_parse(symbols.data(), length, &found) < 0))
        return false;
    if (((found.format == DSC_FORMAT_ATIS) ? atisOn : dscOn) == false)
        return false;

    // Distress alerts come five times in a row
    uint32_t hash = 0;
    for (int i = 0; i < length; i++)
        hash = (hash * 31U) + symbols[i];
    const bool again = (hash == lastHash) && (quiet < AGAIN)
                    && (found.format != DSC_FORMAT_ATIS);
    lastHash = hash;
    quiet = 0;
    last = found;

    return again == false;
}

bool DscDecoder::takeSymbol(const uint8_t symbol)
{
    store(place, symbol);
    place++;

    bad = (symbol == DSC_SYMBOL_BAD) ? (bad + 1) : 0;
    if ((bad >= BAD_MAX) || (place >= (DATA_START + (2 * DSC_CALL_MAX)))) {
        receiving = false;
        return false;
    }

    // Each second copy may complete the call
    if (((place % 2) == 1) || (place <= (DATA_START + SPREAD)))
        return false;
    return finish((place - DATA_START - SPREAD + 1) / 2);
}

bool DscDecoder::takeBit(const bool bit)
{
    shift = static_cast<uint16_t>((shift << 1) | (bit ? 1 : 0));
    const uint8_t symbol = dsc_symbol(shift & 0x3FF);
    recent[recentPos] = symbol;
    recentPos = (recentPos + 1) % RECENT;
    if (quiet < AGAIN)
        quiet++;

    if (receiving) {
        bits++;
        if (bits < DSC_SYMBOL_BITS)
            return false;
        bits = 0;
        return takeSymbol(symbol);
    }

    if (findPhasing()) {
        receiving = true;
        bits = 0;
        bad = 0;
    }

    return false;
}

bool DscDecoder::update(const int16_t *samples, const size_t count)
{
    bool found = false;

    for (size_t i = 0; i < count; i++) {
        if (slicer.update(samples[i]) && takeBit(slicer.bit()))
            found = true;
    }

    return found;
}
