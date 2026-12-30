/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_SMSPACKET_H
#define M17_SMSPACKET_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/M17/Packet.hpp"
#include <array>
#include <cstddef>

namespace M17
{

/**
 * M17 text message, the data of a packet of the SMS protocol (M17
 * specification 3.6.1): the text and its terminating null byte. Messages
 * here are ASCII: other characters received become '?', and the text is cut
 * at TEXT_MAX characters.
 */
class SmsPacket
{
public:
    static constexpr size_t TEXT_MAX = 64; ///< Longest text sent.

    /**
     * Constructor.
     */
    SmsPacket();

    /**
     * Destructor.
     */
    ~SmsPacket();

    /**
     * Build the packet of a text message.
     *
     * @param text: text, NUL terminated, up to TEXT_MAX characters.
     * @param packet: destination.
     * @return false for an empty or too long text.
     */
    static bool encode(const char *text, Packet &packet);

    /**
     * Read a received packet.
     *
     * @param packet: the packet, whole.
     * @return true if it is a text message, then available from text().
     */
    bool decode(const Packet &packet);

    /**
     * @return the last text message received, NUL terminated.
     */
    const char *text() const
    {
        return message.data();
    }

private:
    std::array<char, TEXT_MAX + 1> message; ///< Last text received.
};

} // namespace M17

#endif // M17_SMSPACKET_H
