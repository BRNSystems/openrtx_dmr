/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/Bundle.hpp"
#include <cstring>

using namespace M17;

constexpr size_t Bundle::ITEM_HEADER;

static const uint8_t mark[] = { 0x4F, 0xC6 };

void Bundle::start(LongPacket &bundle)
{
    bundle.build(PacketProtocol::RAW, mark, sizeof(mark));
}

bool Bundle::add(LongPacket &bundle, const Packet &packet)
{
    const size_t len = packet.size();
    if ((ITEM_HEADER + len) > (LongPacket::MAX_DATA - bundle.size()))
        return false;

    const uint8_t header[ITEM_HEADER] = {
        static_cast<uint8_t>(packet.protocol()),
        static_cast<uint8_t>(len >> 8),
        static_cast<uint8_t>(len),
    };
    return bundle.append(header, sizeof(header))
        && bundle.append(packet.data(), len);
}

bool Bundle::is(const LongPacket &packet)
{
    return packet.is(PacketProtocol::RAW) && (packet.size() >= sizeof(mark))
        && (memcmp(packet.data(), mark, sizeof(mark)) == 0);
}

bool Bundle::next(const LongPacket &bundle, size_t &pos, Item &item)
{
    if (pos == 0)
        pos = sizeof(mark);

    const size_t size = bundle.size();
    if ((pos + ITEM_HEADER) > size)
        return false;

    const uint8_t *header = bundle.data() + pos;
    const size_t len = (header[1] << 8) | header[2];
    if (len > (size - pos - ITEM_HEADER))
        return false;

    item = { header + ITEM_HEADER, len,
             static_cast<PacketProtocol>(header[0]) };
    pos += ITEM_HEADER + len;
    return true;
}

size_t Bundle::trim(LongPacket &bundle, const size_t size)
{
    static constexpr size_t AROUND = 1 + LongPacket::CRC_SIZE;

    size_t count = 0;
    size_t end = 0;
    size_t pos = 0;
    Item item;
    while (next(bundle, pos, item)
           && ((count == 0) || ((pos + AROUND) <= size))) {
        end = pos;
        count++;
    }

    if (count > 0)
        bundle.truncate(end);

    return count;
}
