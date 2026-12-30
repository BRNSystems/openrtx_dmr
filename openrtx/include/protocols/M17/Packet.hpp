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
 * The piece of a packet that a frame carries.
 */
struct PacketChunk {
    static constexpr size_t MAX_DATA = 126;

    std::array<uint8_t, MAX_DATA> data;
    uint8_t counter; ///< Number of the frame; in the last one, bytes used.
    bool last;       ///< Last frame of the packet.
};

/**
 * A packet sent in Packet Mode (M17 specification 3.6): one byte of protocol
 * identifier, the data, and the CRC of both, big endian, split in packet
 * frames of 25 bytes, or more in those of our own (FastFormat.hpp). The same
 * object builds packets to send and puts received ones together, one at a time.
 *
 * @tparam CAPACITY: most bytes, with the identifier and the CRC.
 */
template <size_t CAPACITY>
class BasicPacket
{
public:
    static constexpr size_t CRC_SIZE = 2;
    /// Most data in a packet.
    static constexpr size_t MAX_DATA = CAPACITY - CRC_SIZE - 1;

    /**
     * Constructor.
     */
    BasicPacket();

    /**
     * Destructor.
     */
    ~BasicPacket();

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
     * Add data to the packet built.
     *
     * @param data: the data.
     * @param len: its length.
     * @return false if it does not fit, then the packet is as it was.
     */
    bool append(const void *data, const size_t len);

    /**
     * Cut the end of the packet built off.
     *
     * @param len: bytes of data to keep, up to size().
     */
    void truncate(const size_t len);

    /**
     * @param size: bytes of the packet in a frame.
     * @return the number of frames of the packet built.
     */
    size_t frames(const size_t size = PacketFrame::DATA_SIZE) const;

    /**
     * Get a piece of the packet built.
     *
     * @param index: frame, less than frames().
     * @param size: bytes of the packet in a frame.
     * @param chunk: filled, zeros after the end of the packet.
     */
    void getChunk(const size_t index, const size_t size,
                  PacketChunk &chunk) const;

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
     * Add a received piece of a packet, as addFrame().
     *
     * @param chunk: the piece.
     * @param size: bytes of the packet in a frame.
     * @return true when it completes a packet with a right CRC.
     */
    bool addChunk(const PacketChunk &chunk, const size_t size);

    /**
     * Put a received piece in its place, whatever the order; check() follows
     * once all are there.
     *
     * @param index: its number.
     * @param chunk: the piece.
     * @param size: bytes of the packet in a frame.
     * @return false if it cannot be of a packet.
     */
    bool place(const size_t index, const PacketChunk &chunk, const size_t size);

    /**
     * Check a packet put together by place().
     *
     * @return true if its CRC is right.
     */
    bool check();

    /**
     * Get the piece a packet frame of M17 carries.
     *
     * @param frame: received packet frame.
     * @param chunk: filled.
     */
    static void toChunk(const PacketFrame &frame, PacketChunk &chunk);

    /**
     * @return true if the packet is of the given protocol.
     */
    bool is(const PacketProtocol protocol) const;

    /**
     * @return what the data is, by the identifier.
     */
    PacketProtocol protocol() const;

    /**
     * @return the data, after the protocol identifier.
     */
    const uint8_t *data() const;

    /**
     * @return bytes of data, 0 without a packet.
     */
    size_t size() const;

private:
    /**
     * Put the CRC after the identifier and the data, and end the packet.
     *
     * @param len: bytes of data.
     */
    void finish(const size_t len);

    /**
     * @return true if the bytes received end with their CRC.
     */
    bool checkCrc() const;

    std::array<uint8_t, CAPACITY> bytes;
    size_t length;     ///< Bytes used, with the identifier and the CRC.
    uint8_t nextFrame; ///< Expected frame counter.
    bool complete;     ///< bytes holds a whole packet.
};

/// Frames of a transmission of M17.
static constexpr size_t MAX_PACKET_FRAMES = 33;

/// Packet of M17.
using Packet = BasicPacket<MAX_PACKET_FRAMES * PacketFrame::DATA_SIZE>;

/// One of our own confirmed ones: six IP packets of 500 bytes, see Bundle.hpp.
using LongPacket = BasicPacket<3024>;

} // namespace M17

#endif // M17_PACKET_H
