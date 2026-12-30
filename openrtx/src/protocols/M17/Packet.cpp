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

Packet::Packet()
{
    bytes.fill(0);
    reset();
}

Packet::~Packet()
{
}

void Packet::reset()
{
    length = 0;
    nextFrame = 0;
    complete = false;
}

bool Packet::build(const PacketProtocol protocol, const void *data,
                   const size_t len)
{
    reset();
    if (len > MAX_DATA)
        return false;

    bytes.fill(0);
    bytes[0] = static_cast<uint8_t>(protocol);
    memcpy(&bytes[1], data, len);
    length = 1 + len;

    const uint16_t crc = crc_m17(bytes.data(), length);
    bytes[length++] = crc >> 8;
    bytes[length++] = crc & 0xFF;
    complete = true;
    return true;
}

size_t Packet::frames(const size_t size) const
{
    return (length + size - 1) / size;
}

void Packet::getChunk(const size_t index, const size_t size,
                      PacketChunk &chunk) const
{
    const size_t start = index * size;
    const size_t left = std::min(length - start, size);

    chunk.data.fill(0);
    memcpy(chunk.data.data(), &bytes[start], left);
    chunk.last = ((index + 1) == frames(size));
    chunk.counter = chunk.last ? left : index;
}

void Packet::getFrame(const size_t index, PacketFrame &frame) const
{
    PacketChunk chunk;
    getChunk(index, PacketFrame::DATA_SIZE, chunk);

    frame.clear();
    memcpy(frame.data(), chunk.data.data(), PacketFrame::DATA_SIZE);
    frame.setEof(chunk.last);
    frame.setCounter(chunk.counter);
}

void Packet::toChunk(const PacketFrame &frame, PacketChunk &chunk)
{
    memcpy(chunk.data.data(), frame.data(), PacketFrame::DATA_SIZE);
    chunk.last = frame.isEof();
    chunk.counter = frame.getCounter();
}

bool Packet::addFrame(const PacketFrame &frame)
{
    PacketChunk chunk;
    toChunk(frame, chunk);

    return addChunk(chunk, PacketFrame::DATA_SIZE);
}

bool Packet::addChunk(const PacketChunk &chunk, const size_t size)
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

bool Packet::place(const size_t index, const PacketChunk &chunk,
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

bool Packet::check()
{
    complete = checkCrc();
    return complete;
}

bool Packet::checkCrc() const
{
    if (length <= CRC_SIZE)
        return false;

    const size_t dataLen = length - CRC_SIZE;
    const uint16_t crc = (bytes[dataLen] << 8) | bytes[dataLen + 1];
    return crc == crc_m17(bytes.data(), dataLen);
}

bool Packet::is(const PacketProtocol protocol) const
{
    return complete && (bytes[0] == static_cast<uint8_t>(protocol));
}

const uint8_t *Packet::data() const
{
    return &bytes[1];
}

size_t Packet::size() const
{
    return complete ? (length - CRC_SIZE - 1) : 0;
}
