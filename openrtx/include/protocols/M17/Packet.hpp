/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_PACKET_H
#define M17_PACKET_H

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
 * Protocol identifiers of packets, M17 specification 3.0.0-draft, table 3.5
 * (https://m17project.org/wp-content/uploads/2025/11/M17_spec.pdf).
 */
enum class PacketProtocol : uint8_t {
    RAW = 0x00,
    IPV4 = 0x04,
    SMS = 0x05,
};

/**
 * A packet sent in Packet Mode (M17 specification 3.6): one byte of protocol
 * identifier, the data, and the CRC of both, big endian, split in packet
 * frames of 25 bytes. The same object builds packets to send and puts
 * received ones together, one at a time.
 */
class Packet
{
public:
    static constexpr size_t MAX_FRAMES = 33; ///< Frames of a transmission.
    static constexpr size_t CRC_SIZE = 2;
    /// Most data in a packet.
    static constexpr size_t MAX_DATA = (MAX_FRAMES * PacketFrame::DATA_SIZE)
                                     - CRC_SIZE - 1;

    /**
     * Constructor.
     */
    Packet();

    /**
     * Destructor.
     */
    ~Packet();

    /**
     * Forget the packet.
     */
    void reset();

    /**
     * Build a packet to send.
     *
     * @param protocol: what the data is.
     * @param data: the data.
     * @param len: its length, up to MAX_DATA.
     * @return false if the data is too long, then the packet is empty.
     */
    bool build(const PacketProtocol protocol, const void *data,
               const size_t len);

    /**
     * @return the number of packet frames of the packet built.
     */
    size_t frames() const;

    /**
     * Get a frame of the packet built.
     *
     * @param index: frame, less than frames().
     * @param frame: filled.
     */
    void getFrame(const size_t index, PacketFrame &frame) const;

    /**
     * Add a received packet frame.
     *
     * @param frame: received packet frame.
     * @return true when the frame completes a packet with a right CRC. It
     * stays available until the next frame.
     */
    bool addFrame(const PacketFrame &frame);

    /**
     * @return true if the packet is of the given protocol.
     */
    bool is(const PacketProtocol protocol) const;

    /**
     * @return the data, after the protocol identifier.
     */
    const uint8_t *data() const;

    /**
     * @return bytes of data, 0 without a packet.
     */
    size_t size() const;

private:
    std::array<uint8_t, MAX_FRAMES * PacketFrame::DATA_SIZE> bytes;
    size_t length;     ///< Bytes used, with the identifier and the CRC.
    uint8_t nextFrame; ///< Expected frame counter.
    bool complete;     ///< bytes holds a whole packet.
};

} // namespace M17

#endif // M17_PACKET_H
