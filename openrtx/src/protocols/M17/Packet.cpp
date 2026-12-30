/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/Packet.hpp"
#include "core/crc.h"
#include <algorithm>
#include <cstring>

using namespace M17;

template <size_t CAPACITY>
BasicPacket<CAPACITY>::BasicPacket()
{
    bytes.fill(0);
    reset();
}

template <size_t CAPACITY>
BasicPacket<CAPACITY>::~BasicPacket()
{
}

template <size_t CAPACITY>
void BasicPacket<CAPACITY>::reset()
{
    length = 0;
    nextFrame = 0;
    complete = false;
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::build(const PacketProtocol protocol,
                                  const void *data, const size_t len)
{
    reset();
    if (len > MAX_DATA)
        return false;

    bytes.fill(0);
    bytes[0] = static_cast<uint8_t>(protocol);
    memcpy(&bytes[1], data, len);
    finish(len);
    return true;
}

template <size_t CAPACITY>
void BasicPacket<CAPACITY>::finish(const size_t len)
{
    length = 1 + len;

    const uint16_t crc = crc_m17(bytes.data(), length);
    bytes[length++] = crc >> 8;
    bytes[length++] = crc & 0xFF;
    complete = true;
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::append(const void *data, const size_t len)
{
    const size_t before = size();
    if (!complete || (len > (MAX_DATA - before)))
        return false;

    memcpy(&bytes[1 + before], data, len);
    finish(before + len);
    return true;
}

template <size_t CAPACITY>
void BasicPacket<CAPACITY>::truncate(const size_t len)
{
    if (len < size())
        finish(len);
}

template <size_t CAPACITY>
size_t BasicPacket<CAPACITY>::frames(const size_t size) const
{
    return (length + size - 1) / size;
}

template <size_t CAPACITY>
void BasicPacket<CAPACITY>::getChunk(const size_t index, const size_t size,
                                     PacketChunk &chunk) const
{
    const size_t start = index * size;
    const size_t left = std::min(length - start, size);

    chunk.data.fill(0);
    memcpy(chunk.data.data(), &bytes[start], left);
    chunk.last = ((index + 1) == frames(size));
    chunk.counter = chunk.last ? left : index;
}

template <size_t CAPACITY>
void BasicPacket<CAPACITY>::getFrame(const size_t index,
                                     PacketFrame &frame) const
{
    PacketChunk chunk;
    getChunk(index, PacketFrame::DATA_SIZE, chunk);

    frame.clear();
    memcpy(frame.data(), chunk.data.data(), PacketFrame::DATA_SIZE);
    frame.setEof(chunk.last);
    frame.setCounter(chunk.counter);
}

template <size_t CAPACITY>
void BasicPacket<CAPACITY>::toChunk(const PacketFrame &frame,
                                    PacketChunk &chunk)
{
    memcpy(chunk.data.data(), frame.data(), PacketFrame::DATA_SIZE);
    chunk.last = frame.isEof();
    chunk.counter = frame.getCounter();
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::addFrame(const PacketFrame &frame)
{
    PacketChunk chunk;
    toChunk(frame, chunk);

    return addChunk(chunk, PacketFrame::DATA_SIZE);
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::addChunk(const PacketChunk &chunk,
                                     const size_t size)
{
    // After a whole packet, and on a first frame, a new one starts
    if (complete || (!chunk.last && (chunk.counter == 0)))
        reset();

    const size_t used = chunk.last ? chunk.counter : size;
    const size_t before = length;
    const bool fits = (used >= 1) && (used <= size)
                   && ((length + used) <= bytes.size());

    // A gap drops the packet
    if (!fits || (!chunk.last && (chunk.counter != nextFrame))) {
        reset();
        return false;
    }

    memcpy(&bytes[length], chunk.data.data(), used);
    length += used;
    nextFrame++;
    if (!chunk.last)
        return false;

    complete = checkCrc();
    if (!complete && (before != 0)) {
        // The end of the packet before may be lost, and this one be a whole one
        reset();
        memcpy(bytes.data(), chunk.data.data(), used);
        length = used;
        complete = checkCrc();
    }

    if (!complete)
        reset();

    return complete;
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::place(const size_t index, const PacketChunk &chunk,
                                  const size_t size)
{
    const size_t used = chunk.last ? chunk.counter : size;
    const size_t start = index * size;
    if ((used < 1) || (used > size) || ((start + used) > bytes.size()))
        return false;

    memcpy(&bytes[start], chunk.data.data(), used);
    complete = false;
    if (chunk.last)
        length = start + used;

    return true;
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::check()
{
    complete = checkCrc();
    return complete;
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::checkCrc() const
{
    if (length <= CRC_SIZE)
        return false;

    const size_t dataLen = length - CRC_SIZE;
    const uint16_t crc = (bytes[dataLen] << 8) | bytes[dataLen + 1];
    return crc == crc_m17(bytes.data(), dataLen);
}

template <size_t CAPACITY>
bool BasicPacket<CAPACITY>::is(const PacketProtocol protocol) const
{
    return complete && (bytes[0] == static_cast<uint8_t>(protocol));
}

template <size_t CAPACITY>
PacketProtocol BasicPacket<CAPACITY>::protocol() const
{
    return static_cast<PacketProtocol>(bytes[0]);
}

template <size_t CAPACITY>
const uint8_t *BasicPacket<CAPACITY>::data() const
{
    return &bytes[1];
}

template <size_t CAPACITY>
size_t BasicPacket<CAPACITY>::size() const
{
    return complete ? (length - CRC_SIZE - 1) : 0;
}

template class M17::BasicPacket<Packet::MAX_DATA + Packet::CRC_SIZE + 1>;
template class M17::BasicPacket<LongPacket::MAX_DATA + LongPacket::CRC_SIZE + 1>;
