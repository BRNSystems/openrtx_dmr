/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_BUNDLE_H
#define M17_BUNDLE_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>
#include "protocols/M17/Packet.hpp"

namespace M17
{

/**
 * Several packets in a long one, to be confirmed together. Of our own,
 * docs/specs/ip-over-m17.md.
 */
class Bundle
{
public:
    /**
     * A packet of a bundle.
     */
    struct Item {
        const uint8_t *data;     ///< Its data, in the bundle.
        size_t len;              ///< Bytes of data.
        PacketProtocol protocol; ///< What the data is.
    };

    /**
     * Begin a bundle.
     *
     * @param bundle: becomes one without packets.
     */
    static void start(LongPacket &bundle);

    /**
     * Add a packet.
     *
     * @param bundle: the bundle.
     * @param packet: the packet.
     * @return false if it does not fit.
     */
    static bool add(LongPacket &bundle, const Packet &packet);

    /**
     * @param packet: a whole packet.
     * @return true if it is a bundle.
     */
    static bool is(const LongPacket &packet);

    /**
     * Get the packets of a bundle one by one. It may come from anywhere.
     *
     * @param bundle: the bundle.
     * @param pos: 0 for the first packet, moved on to the next one.
     * @param item: filled.
     * @return false after the last one, or at one that is damaged.
     */
    static bool next(const LongPacket &bundle, size_t &pos, Item &item);

    /**
     * Drop packets from the end of a bundle until it is short enough.
     *
     * @param bundle: the bundle; its first packet stays in any case.
     * @param size: most bytes, with the identifier and the CRC.
     * @return packets left.
     */
    static size_t trim(LongPacket &bundle, const size_t size);

    static constexpr size_t ITEM_HEADER = 3; ///< Bytes before each packet.
};

} // namespace M17

#endif // M17_BUNDLE_H
