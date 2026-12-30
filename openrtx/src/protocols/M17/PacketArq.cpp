/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/PacketArq.hpp"
#include <algorithm>
#include <cerrno>

using namespace M17;

/**
 * Places in the block. Numbers are big endian, as all of M17.
 */
enum arqLayout {
    POS_KIND = 0,   ///< MARK and enum ArqKind.
    POS_SEQ = 1,    ///< Number of the packet.
    POS_SRC = 2,    ///< Three bytes.
    POS_DST = 5,    ///< Three bytes.
    POS_TOTAL = 8,  ///< Frames of the packet.
    POS_FRAMES = 9, ///< Five bytes.
    STATION_BYTES = 3,
    FRAMES_BYTES = 5,
    MARK = 0xA0, ///< In the high half of the first byte.
};

constexpr size_t ArqSender::MAX_FRAMES;
constexpr uint8_t ArqSender::TRIES;
constexpr long long ArqSender::ANSWER_MS;

static uint64_t allFrames(const size_t total)
{
    return (UINT64_C(1) << total) - 1;
}

static void put(uint8_t *to, uint64_t value, const size_t bytes)
{
    for (size_t i = bytes; i > 0; i--) {
        to[i - 1] = static_cast<uint8_t>(value);
        value >>= 8;
    }
}

static uint64_t get(const uint8_t *from, const size_t bytes)
{
    uint64_t value = 0;
    for (size_t i = 0; i < bytes; i++)
        value = (value << 8) | from[i];
    return value;
}

void ArqInfo::store(meta_t &meta) const
{
    uint8_t *raw = meta.raw_data;

    raw[POS_KIND] = MARK | static_cast<uint8_t>(kind);
    raw[POS_SEQ] = seq;
    put(&raw[POS_SRC], src, STATION_BYTES);
    put(&raw[POS_DST], dst, STATION_BYTES);
    raw[POS_TOTAL] = total;
    put(&raw[POS_FRAMES], frames, FRAMES_BYTES);
}

bool ArqInfo::load(const meta_t &meta)
{
    const uint8_t *raw = meta.raw_data;

    kind = ArqKind::NONE;
    const uint8_t received = raw[POS_KIND] ^ MARK;
    if ((received != static_cast<uint8_t>(ArqKind::DATA))
        && (received != static_cast<uint8_t>(ArqKind::ANSWER)))
        return false;

    seq = raw[POS_SEQ];
    src = get(&raw[POS_SRC], STATION_BYTES);
    dst = get(&raw[POS_DST], STATION_BYTES);
    total = raw[POS_TOTAL];
    frames = get(&raw[POS_FRAMES], FRAMES_BYTES);

    if ((total == 0) || (total > ArqSender::MAX_FRAMES)
        || ((frames & ~allFrames(total)) != 0))
        return false;

    kind = static_cast<ArqKind>(received);
    return true;
}

ArqSender::ArqSender()
    : deadline(0)
    , info()
    , missing(0)
    , result(0)
    , position(0)
    , triesLeft(0)
    , lost(0)
    , first(false)
    , seq(0)
    , numbered(false)
    , state(State::IDLE)
{
}

ArqSender::~ArqSender()
{
}

void ArqSender::start(const uint32_t src, const uint32_t dst,
                      const size_t total, const uint8_t tries,
                      const long long now)
{
    seq = numbered ? (seq + 1) : static_cast<uint8_t>(now);
    numbered = true;
    missing = allFrames(total);
    info = {
        missing, src, dst, ArqKind::DATA, seq, static_cast<uint8_t>(total)
    };
    triesLeft = tries;
    lost = total;
    first = true;
    state = State::READY;
}

bool ArqSender::busy() const
{
    return state != State::IDLE;
}

bool ArqSender::ready() const
{
    return state == State::READY;
}

const ArqInfo &ArqSender::begin()
{
    info.frames = missing;
    position = 0;
    triesLeft--;
    state = State::SENDING;
    return info;
}

bool ArqSender::next(size_t &index)
{
    while (position < info.total) {
        index = position++;
        if ((info.frames >> index) & 1)
            return true;
    }

    return false;
}

void ArqSender::sent(const long long now)
{
    if (state != State::SENDING)
        return;

    state = State::WAITING;
    deadline = now + ANSWER_MS;
}

void ArqSender::answer(const ArqInfo &received)
{
    if ((state != State::WAITING) || (received.kind != ArqKind::ANSWER)
        || (received.src != info.dst) || (received.dst != info.src)
        || (received.seq != info.seq) || (received.total != info.total))
        return;

    missing = allFrames(info.total) & ~received.frames;
    if (first) {
        lost = __builtin_popcountll(missing);
        first = false;
    }

    if (missing == 0) {
        result = 0;
        state = State::ENDED;
        return;
    }

    retry(-EIO);
}

bool ArqSender::poll(const long long now, int &ended)
{
    if ((state == State::WAITING) && (now >= deadline))
        retry(-ETIMEDOUT);

    if (state != State::ENDED)
        return false;

    ended = result;
    state = State::IDLE;
    return true;
}

size_t ArqSender::firstLost() const
{
    return lost;
}

void ArqSender::abort()
{
    state = State::IDLE;
}

void ArqSender::retry(const int error)
{
    first = false;
    result = error;
    state = (triesLeft > 0) ? State::READY : State::ENDED;
}

ArqReceiver::ArqReceiver()
{
    reset();
}

ArqReceiver::~ArqReceiver()
{
}

void ArqReceiver::reset()
{
    info = ArqInfo();
    frames = 0;
    weights.fill(0);
    done = false;
    pending = false;
}

bool ArqReceiver::begin(const ArqInfo &received)
{
    const bool same = (info.kind == ArqKind::DATA) && (received.src == info.src)
                   && (received.dst == info.dst) && (received.seq == info.seq)
                   && (received.total == info.total);

    info = received;
    pending = true;
    if (same)
        return false;

    frames = 0;
    done = false;
    return true;
}

bool ArqReceiver::place(const uint8_t counter, const bool last,
                        size_t &index) const
{
    if ((info.kind != ArqKind::DATA) || done)
        return false;

    index = last ? (info.total - 1U) : counter;
    // Only the last frame has the mark of the last one
    if ((index >= info.total) || (last != (index == (info.total - 1U))))
        return false;

    return ((info.frames >> index) & 1) != 0;
}

void ArqReceiver::add(const size_t index, const uint8_t weight)
{
    weights[index] = weight;
    frames |= UINT64_C(1) << index;
}

bool ArqReceiver::full() const
{
    return (info.kind == ArqKind::DATA) && !done
        && (frames == allFrames(info.total));
}

void ArqReceiver::checked(const bool good)
{
    done = good;
    if (good)
        return;

    // Which one is wrong is not known: the worst, and those near it
    const uint8_t worst = *std::max_element(weights.begin(),
                                            weights.begin() + info.total);
    for (size_t i = 0; i < info.total; i++) {
        if ((weights[i] * 2) >= worst)
            frames &= ~(UINT64_C(1) << i);
    }
}

bool ArqReceiver::takeAnswer(const uint32_t own, ArqInfo &answer)
{
    if (!pending || (own == 0) || (info.dst != own))
        return false;

    pending = false;
    answer = info;
    answer.kind = ArqKind::ANSWER;
    answer.src = own;
    answer.dst = info.src;
    answer.frames = frames;
    return true;
}
