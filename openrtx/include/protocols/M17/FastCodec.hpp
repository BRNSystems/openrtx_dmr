/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_FASTCODEC_H
#define M17_FASTCODEC_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/M17/ConvolutionalEncoder.hpp"
#include "protocols/M17/FastFormat.hpp"
#include "protocols/M17/Packet.hpp"
#include "protocols/M17/Viterbi.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace M17
{

/**
 * Coder of the fast packet frames, docs/specs/m17-fast.md: the bytes of a
 * frame to its symbols and back. The sync word is not its business.
 */
class FastCodec
{
public:
    /**
     * Constructor.
     */
    FastCodec();

    /**
     * Destructor.
     */
    ~FastCodec();

    /**
     * Encode a frame.
     *
     * @param format: how the frame is sent.
     * @param chunk: the piece of a packet.
     * @param symbols: filled with the format's number of symbols, odd numbers
     * from -(levels - 1) to levels - 1.
     */
    void encode(const FastFormat &format, const PacketChunk &chunk,
                int8_t *symbols);

    /**
     * Decode a frame. Whether it is right only the CRC of the packet tells.
     *
     * @param format: how the frame is sent.
     * @param symbols: the symbols received, 1 being the lowest positive level.
     * @param chunk: filled with the piece of a packet.
     * @return coded bits corrected, in thousandths of all.
     */
    uint32_t decode(const FastFormat &format, const float *symbols,
                PacketChunk &chunk);

private:
    /**
     * Turn received symbols into the probabilities of the coded bits.
     */
    void demap(const FastFormat &format, const float *symbols);

    /// Bytes of a frame, with the one of the counter and that of the tail.
    static constexpr size_t MAX_BYTES = FastFormat::MAX_DATA + 2;
    /// Bits that go into the coder, with the tail.
    static constexpr size_t MAX_STEPS = ((FastFormat::MAX_DATA + 1) * 8) + 4;

    ConvolutionalEncoder encoder;
    BasicSoftViterbi<MAX_STEPS> viterbi;
    std::array<uint8_t, MAX_BYTES> bytes; ///< Frame, before the coding.
    /// Bits received, in the order of the coder, 0xFFFF a sure one.
    std::array<uint16_t, FastFormat::MAX_BITS> soft;
};

} // namespace M17

#endif // M17_FASTCODEC_H
