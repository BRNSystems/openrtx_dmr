/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/SmsPacket.hpp"
#include <cstring>

using namespace M17;

SmsPacket::SmsPacket()
{
    message.fill('\0');
}

SmsPacket::~SmsPacket()
{
}

bool SmsPacket::encode(const char *text, Packet &packet)
{
    const size_t len = strnlen(text, TEXT_MAX + 1);

    if ((len == 0) || (len > TEXT_MAX))
        return false;

    // With the terminating null byte
    return packet.build(PacketProtocol::SMS, text, len + 1);
}

bool SmsPacket::decode(const Packet &packet)
{
    if (packet.is(PacketProtocol::SMS) == false)
        return false;

    const uint8_t *data = packet.data();
    size_t n = 0;
    for (size_t i = 0; (i < packet.size()) && (data[i] != 0) && (n < TEXT_MAX);
         i++) {
        const uint8_t c = data[i];
        if ((c & 0xC0) == 0x80)
            continue; // Rest of a UTF-8 character, already a '?'

        message[n++] = ((c >= 0x20) && (c < 0x7F)) ? c : '?';
    }

    message[n] = '\0';
    return n > 0;
}
