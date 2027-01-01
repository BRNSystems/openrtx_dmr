/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef IL2P_RECEIVER_H
#define IL2P_RECEIVER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/FskSlicer.hpp"
#include "protocols/data/il2p.h"

/**
 * Receiver for IL2P packets sent as 4800 baud FSK
 * (docs/specs/packet-4800.md).
 */
class Il2pReceiver
{
public:
    static constexpr uint32_t SAMPLE_RATE = 24000; ///< Of the baseband.
    static constexpr uint32_t BAUD = 4800;

    /**
     * Constructor.
     */
    Il2pReceiver();

    /**
     * Destructor.
     */
    ~Il2pReceiver();

    /**
     * Process baseband samples.
     *
     * @param samples: samples at SAMPLE_RATE, of either polarity.
     * @param count: number of them, shorter than a packet.
     * @return true if data() is a new frame.
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return the last AX.25 frame, without flags and FCS.
     */
    const uint8_t *data() const
    {
        return frame.data();
    }

    /**
     * @return bytes of it.
     */
    size_t length() const
    {
        return frameLength;
    }

private:
    static constexpr size_t SAMPLES_PER_BIT = SAMPLE_RATE / BAUD;
    static constexpr size_t SYNC_BITS = IL2P_SYNC_BYTES * 8;
    static constexpr size_t MAX_WRONG = 1; ///< Wrong bits in the sync word.

    /**
     * The sync word as symbols, +1 and -1.
     */
    static std::array<int8_t, SYNC_BITS> syncword();

    /**
     * Put the next bit into the packet.
     *
     * @return true if the packet was the last one waited for and is good.
     */
    bool takeBit(const bool bit);

    FskSlicer<SYNC_BITS, SAMPLES_PER_BIT> slicer;
    size_t bits;        ///< Bits of the packet received.
    size_t wanted;      ///< Bits to wait for.
    size_t frameLength; ///< Bytes of the last frame.
    std::array<uint8_t, IL2P_PACKET_MAX - IL2P_SYNC_BYTES> packet;
    std::array<uint8_t, IL2P_AX25_MAX> frame;
};

#endif // IL2P_RECEIVER_H
