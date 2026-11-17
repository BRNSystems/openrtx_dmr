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

#include "protocols/M17/PacketFrame.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace M17
{

/**
 * M17 text message, sent in Packet Mode (M17 specification, "Packet Mode"
 * and "Packet Data"): protocol identifier 0x05, the text, its terminating
 * null byte, and the CRC of all of them, big endian, split in packet frames
 * of 25 bytes. Messages here are ASCII: other characters received become
 * '?', and the text is cut at TEXT_MAX characters.
 */
class SmsPacket
{
public:
    static constexpr size_t TEXT_MAX = 64; ///< Longest text sent.

    /// Packet frames of the longest text sent.
    static constexpr size_t MAX_FRAMES =
        (1 + TEXT_MAX + 1 + 2 + PacketFrame::DATA_SIZE - 1)
        / PacketFrame::DATA_SIZE;

    /**
     * Constructor.
     */
    SmsPacket();

    /**
     * Destructor.
     */
    ~SmsPacket();

    /**
     * Build the packet frames of a text message.
     *
     * @param text: text, NUL terminated, up to TEXT_MAX characters.
     * @param frames: destination.
     * @return the number of frames, 0 for an empty or too long text.
     */
    size_t encode(const char *text,
                  std::array<PacketFrame, MAX_FRAMES> &frames) const;

    /**
     * Forget the packet being received.
     */
    void reset();

    /**
     * Add a received packet frame to the packet being reassembled.
     *
     * @param frame: received packet frame.
     * @return true when the frame completes a valid text message, then
     * available from text().
     */
    bool addFrame(const PacketFrame &frame);

    /**
     * @return the last text message received, NUL terminated.
     */
    const char *text() const
    {
        return message.data();
    }

private:
    /**
     * Read the text of the complete packet; check its CRC and protocol.
     *
     * @return true if it is a text message.
     */
    bool decode();

    static constexpr uint8_t PROTOCOL_SMS = 0x05;
    static constexpr size_t CRC_SIZE = 2;
    static constexpr size_t MAX_PACKET_FRAMES = 33;
    static constexpr size_t PACKET_MAX =
        MAX_PACKET_FRAMES * PacketFrame::DATA_SIZE;

    std::array<uint8_t, PACKET_MAX> packet; ///< Packet being received.
    std::array<char, TEXT_MAX + 1> message; ///< Last text received.
    size_t length;                          ///< Bytes in packet.
    uint8_t nextFrame;                      ///< Expected frame counter.
};

} // namespace M17

#endif // M17_SMSPACKET_H
