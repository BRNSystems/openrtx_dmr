/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/Packet.hpp"
#include "core/crc.h"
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

size_t Packet::frames() const
{
    return (length + PacketFrame::DATA_SIZE - 1) / PacketFrame::DATA_SIZE;
}

void Packet::getFrame(const size_t index, PacketFrame &frame) const
{
    const size_t start = index * PacketFrame::DATA_SIZE;
    const bool last = ((index + 1) == frames());

    frame.clear();
    memcpy(frame.data(), &bytes[start], PacketFrame::DATA_SIZE);
    frame.setEof(last);
    frame.setCounter(last ? (length - start) : index);
}

bool Packet::addFrame(const PacketFrame &frame)
{
    const uint8_t counter = frame.getCounter();

    // After a whole packet, and on a first frame, a new one starts
    if (complete || ((frame.isEof() == false) && (counter == 0)))
        reset();

    if (frame.isEof() == false) {
        // A gap drops the packet
        if ((counter != nextFrame) || (nextFrame >= (MAX_FRAMES - 1))) {
            reset();
            return false;
        }

        memcpy(&bytes[length], frame.data(), PacketFrame::DATA_SIZE);
        length += PacketFrame::DATA_SIZE;
        nextFrame++;
        return false;
    }

    if ((counter >= 1) && (counter <= PacketFrame::DATA_SIZE)) {
        memcpy(&bytes[length], frame.data(), counter);
        length += counter;
        if (length > CRC_SIZE) {
            const size_t dataLen = length - CRC_SIZE;
            const uint16_t crc = (bytes[dataLen] << 8) | bytes[dataLen + 1];
            complete = (crc == crc_m17(bytes.data(), dataLen));
        }
    }

    if (complete == false)
        reset();

    return complete;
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
