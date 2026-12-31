/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/DSTAR/Coding.hpp"
#include "protocols/DSTAR/SlowDataDecoder.hpp"
#include <algorithm>
#include <cstring>

using namespace DSTAR;

/*
 * Mini headers, chapter 6 of STD7.0, by their upper half.
 */
static constexpr uint8_t KIND_LINE = 0x3;
static constexpr uint8_t KIND_TEXT = 0x4;
static constexpr uint8_t KIND_HEADER = 0x5;
static constexpr uint8_t KIND_FAST = 0x8;
static constexpr uint8_t KIND_FAST_LONG = 0x9;

static constexpr uint8_t TEXT_PARTS = TEXT_LENGTH / 5;
static constexpr uint8_t ALL_PARTS = (1 << TEXT_PARTS) - 1;

constexpr size_t SlowDataDecoder::PART_BYTES;

SlowDataDecoder::SlowDataDecoder()
{
    reset();
}

SlowDataDecoder::~SlowDataDecoder()
{
}

void SlowDataDecoder::reset()
{
    block.fill(0);
    headerBytes.fill(0);
    memset(message, 0, sizeof(message));
    memset(chars, 0, sizeof(chars));
    used = 0;
    headerUsed = 0;
    parts = 0;
    firstHalf = false;
    ended = false;
    fast = false;
}

SlowDataDecoder::Event SlowDataDecoder::take(const data_t &data,
                                             const size_t place)
{
    data_t plain = data;
    Coding::scramble(plain);

    if (place == 1)
        headerUsed = 0;

    if ((place % 2) != 0) {
        std::copy(plain.begin(), plain.end(), block.begin());
        firstHalf = true;
        return Event::NONE;
    }

    if (firstHalf == false)
        return Event::NONE;
    firstHalf = false;
    std::copy(plain.begin(), plain.end(), block.begin() + DATA_BYTES);
    return takeBlock();
}

const char *SlowDataDecoder::text() const
{
    return message;
}

const char *SlowDataDecoder::line() const
{
    return chars;
}

const header_t &SlowDataDecoder::header() const
{
    return headerBytes;
}

bool SlowDataDecoder::isFastData() const
{
    return fast;
}

SlowDataDecoder::Event SlowDataDecoder::takeBlock()
{
    const uint8_t kind = block[0] >> 4;
    const uint8_t low = block[0] & 0x0F;

    fast = (kind == KIND_FAST) || (kind == KIND_FAST_LONG);
    switch (kind) {
        case KIND_LINE:
            return takeLine(low);
        case KIND_TEXT:
            return takeText(low);
        case KIND_HEADER:
            return takeHeader(low);
        default:
            return Event::NONE;
    }
}

SlowDataDecoder::Event SlowDataDecoder::takeText(const size_t part)
{
    if (part >= TEXT_PARTS)
        return Event::NONE;

    for (size_t i = 0; i < PART_BYTES; i++) {
        const uint8_t byte = block[i + 1];
        message[(part * PART_BYTES) + i] = ((byte >= 0x20) && (byte < 0x7F)) ?
                                               static_cast<char>(byte) :
                                               ' ';
    }
    parts |= 1 << part;
    if (parts != ALL_PARTS)
        return Event::NONE;

    parts = 0;
    return Event::TEXT;
}

SlowDataDecoder::Event SlowDataDecoder::takeLine(const size_t length)
{
    Event event = Event::NONE;

    for (size_t i = 1; i <= std::min(length, PART_BYTES); i++) {
        const uint8_t byte = block[i];
        if (ended) {
            ended = false;
            used = 0;
        }
        if ((byte == '\r') || (byte == '\n')) {
            if (used == 0)
                continue;
            // What comes after a line in its last block is lost: a line end
            chars[used] = '\0';
            ended = true;
            event = Event::LINE;
            break;
        }
        if (used < (LINE_SIZE - 1)) {
            chars[used] = static_cast<char>(byte);
            used++;
        }
    }

    return event;
}

SlowDataDecoder::Event SlowDataDecoder::takeHeader(const size_t length)
{
    const size_t count = std::min(length, PART_BYTES);

    if ((headerUsed + count) > HEADER_BYTES) {
        headerUsed = 0;
        return Event::NONE;
    }

    std::copy_n(block.begin() + 1, count, headerBytes.begin() + headerUsed);
    headerUsed += count;
    if (headerUsed < HEADER_BYTES)
        return Event::NONE;

    headerUsed = 0;
    const uint16_t sum = headerBytes[HEADER_BYTES - 2]
                       | (headerBytes[HEADER_BYTES - 1] << 8);
    const bool good = Coding::check(headerBytes.data(), HEADER_BYTES - 2)
                   == sum;
    return good ? Event::HEADER : Event::NONE;
}
