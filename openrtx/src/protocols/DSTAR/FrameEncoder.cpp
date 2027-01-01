/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DSTAR/Coding.hpp"
#include "protocols/DSTAR/FrameEncoder.hpp"
#include <algorithm>
#include <cstring>

using namespace DSTAR;

static constexpr uint8_t MINI_TEXT = 0x40;  ///< Part 0 of the message.
static constexpr uint8_t MINI_EMPTY = 0x66; ///< No data, in all bytes.
static constexpr size_t PART_LENGTH = 5;    ///< Letters in a block.

FrameEncoder::FrameEncoder() : place(0), hasText(false)
{
    headerBits.fill(0);
    memset(message, ' ', sizeof(message));
}

FrameEncoder::~FrameEncoder()
{
}

void FrameEncoder::start(const Header &header, const char *text)
{
    header_t bytes;
    header.build(bytes);
    start(bytes);

    const size_t length = strnlen(text, TEXT_LENGTH);
    memset(message, ' ', sizeof(message));
    memcpy(message, text, length);
    hasText = (length != 0);
}

void FrameEncoder::start(const header_t &header)
{
    Coding::encodeHeader(header, headerBits);
    hasText = false;
    place = 0;
}

bool FrameEncoder::startBit(const size_t place) const
{
    if (place < BIT_SYNC_BITS)
        return (place % 2) == 0;

    size_t at = place - BIT_SYNC_BITS;
    if (at < FRAME_SYNC_BITS)
        return ((FRAME_SYNC >> (FRAME_SYNC_BITS - 1 - at)) & 1) != 0;

    at -= FRAME_SYNC_BITS;
    return ((headerBits[at / 8] >> (at % 8)) & 1) != 0;
}

void FrameEncoder::encodeNext(const voice_t &voice,
                              std::array<uint8_t, FRAME_BITS / 8> &frame)
{
    data_t data;

    makeData(data);
    std::copy(voice.begin(), voice.end(), frame.begin());
    std::copy(data.begin(), data.end(), frame.begin() + VOICE_BYTES);
    place = (place + 1) % SYNC_PERIOD;
}

bool FrameEncoder::endBit(const size_t place)
{
    return ((LAST_FRAME >> (LAST_BITS - 1 - place)) & 1) != 0;
}

void FrameEncoder::makeData(data_t &data) const
{
    if (place == 0) {
        data.fill(0);
        for (size_t i = 0; i < SYNC_BITS; i++) {
            const uint8_t bit = (DATA_SYNC >> (SYNC_BITS - 1 - i)) & 1;
            data[i / 8] |= bit << (i % 8);
        }
        return;
    }

    // Two frames a block; the four blocks with the message come first
    const size_t block = (place - 1) / 2;
    data.fill(MINI_EMPTY);
    if (hasText && (block < (TEXT_LENGTH / PART_LENGTH))) {
        std::array<uint8_t, PART_LENGTH + 1> bytes;
        bytes[0] = MINI_TEXT + block;
        memcpy(&bytes[1], &message[block * PART_LENGTH], PART_LENGTH);
        const size_t half = ((place % 2) != 0) ? 0 : DATA_BYTES;
        std::copy_n(bytes.begin() + half, DATA_BYTES, data.begin());
    }
    Coding::scramble(data);
}
