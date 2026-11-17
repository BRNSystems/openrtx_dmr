/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/SmsPacket.hpp"
#include "core/crc.h"
#include <cstring>

using namespace M17;

SmsPacket::SmsPacket()
{
    message.fill('\0');
    reset();
}

SmsPacket::~SmsPacket()
{
}

size_t SmsPacket::encode(const char *text,
                         std::array<PacketFrame, MAX_FRAMES> &frames) const
{
    size_t textLen = strnlen(text, TEXT_MAX + 1);
    if ((textLen == 0) || (textLen > TEXT_MAX))
        return 0;

    std::array<uint8_t, MAX_FRAMES * PacketFrame::DATA_SIZE> data;
    data.fill(0);

    size_t len = 0;
    data[len++] = PROTOCOL_SMS;
    memcpy(&data[len], text, textLen);
    len += textLen + 1; // Terminating null byte, already zero

    uint16_t crc = crc_m17(data.data(), len);
    data[len++] = crc >> 8;
    data[len++] = crc & 0xFF;

    size_t count = (len + PacketFrame::DATA_SIZE - 1) / PacketFrame::DATA_SIZE;
    for (size_t i = 0; i < count; i++) {
        PacketFrame &frame = frames[i];
        bool last = (i == (count - 1));

        frame.clear();
        memcpy(frame.data(), &data[i * PacketFrame::DATA_SIZE],
               PacketFrame::DATA_SIZE);
        frame.setEof(last);
        frame.setCounter(last ? (len - (i * PacketFrame::DATA_SIZE)) : i);
    }

    return count;
}

void SmsPacket::reset()
{
    length = 0;
    nextFrame = 0;
}

bool SmsPacket::addFrame(const PacketFrame &frame)
{
    uint8_t counter = frame.getCounter();

    if (frame.isEof() == false) {
        // A first frame restarts the packet, a gap drops it
        if (counter == 0)
            reset();
        if ((counter != nextFrame) || (nextFrame >= (MAX_PACKET_FRAMES - 1))) {
            reset();
            return false;
        }

        memcpy(&packet[length], frame.data(), PacketFrame::DATA_SIZE);
        length += PacketFrame::DATA_SIZE;
        nextFrame++;
        return false;
    }

    bool ret = false;
    if ((counter >= 1) && (counter <= PacketFrame::DATA_SIZE)) {
        memcpy(&packet[length], frame.data(), counter);
        length += counter;
        ret = decode();
    }

    reset();
    return ret;
}

bool SmsPacket::decode()
{
    // Protocol, at least a null byte, the CRC
    if ((length < (2 + CRC_SIZE)) || (packet[0] != PROTOCOL_SMS))
        return false;

    size_t dataLen = length - CRC_SIZE;
    uint16_t crc = (packet[dataLen] << 8) | packet[dataLen + 1];
    if (crc != crc_m17(packet.data(), dataLen))
        return false;

    size_t n = 0;
    for (size_t i = 1; (i < dataLen) && (packet[i] != 0) && (n < TEXT_MAX);
         i++) {
        uint8_t c = packet[i];
        if ((c & 0xC0) == 0x80)
            continue; // Rest of a UTF-8 character, already a '?'

        message[n++] = ((c >= 0x20) && (c < 0x7F)) ? c : '?';
    }

    message[n] = '\0';
    return n > 0;
}
