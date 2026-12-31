/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef YSF_FRAME_DECODER_H
#define YSF_FRAME_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/M17/Viterbi.hpp"
#include "protocols/YSF/Constants.hpp"
#include "protocols/YSF/Fich.hpp"
#include <array>
#include <cstdint>

namespace YSF
{

/**
 * Reads received frames: the FICH, the callsigns of a header or of the data
 * channel, and the AMBE+2 frames of V/D mode 2 (DN). Other data types are
 * recognised but not decoded.
 */
class FrameDecoder
{
public:
    /**
     * Constructor.
     */
    FrameDecoder();

    /**
     * Destructor.
     */
    ~FrameDecoder();

    /**
     * Forget the callsigns of the last transmission.
     */
    void reset();

    /**
     * Read a frame: its FICH, then its callsigns when it carries them.
     *
     * @param frame: received frame, starting with the sync word.
     * @return true if its FICH is good.
     */
    bool decode(const frame_t &frame);

    /**
     * @return the FICH of the last frame decoded.
     */
    const Fich &fich() const
    {
        return lastFich;
    }

    /**
     * Read an AMBE+2 frame of a V/D mode 2 communications frame.
     *
     * @param frame: received frame.
     * @param block: 0 to BLOCKS - 1.
     * @param ambe: filled with the AMBE+2 frame, in DMR air order.
     * @return the number of repeated bits that disagreed and were voted.
     */
    uint8_t decodeVoice(const frame_t &frame, const size_t block,
                        ambe_t &ambe) const;

    /**
     * @return the source callsign, space padded; empty until received.
     */
    const callsign_t &source() const
    {
        return src;
    }

    /**
     * @return the destination, space padded; empty until received.
     */
    const callsign_t &destination() const
    {
        return dst;
    }

    /**
     * @return the repeater or VoIP station that sent the signal (DownLink
     * callsign), space padded; empty until received.
     */
    const callsign_t &downlink() const
    {
        return down;
    }

private:
    static constexpr size_t CSD_BYTES = 20; ///< Two callsigns.

    /**
     * The FICH of a frame, into lastFich.
     */
    bool decodeFich(const frame_t &frame);

    /**
     * The callsigns of a header or terminator.
     */
    void decodeHeaderData(const frame_t &frame);

    /**
     * One of the two callsign data fields of a header or terminator.
     *
     * @param frame: received frame.
     * @param offset: of the field in each payload block, bytes.
     * @param csd: filled with its two callsigns.
     * @return true if its CRC matches.
     */
    bool decodeCsd(const frame_t &frame, const size_t offset,
                   std::array<uint8_t, CSD_BYTES> &csd);

    /**
     * The data channel of a V/D mode 2 frame: the destination in frame 0,
     * the source in frame 1, the DownLink callsign in frame 2.
     */
    void decodeDataChannel(const frame_t &frame);

    /**
     * Deinterleave and decode a convolutionally encoded field.
     */
    template <size_t IN, size_t OUT>
    void decodeCoded(const std::array<uint8_t, IN> &in,
                     std::array<uint8_t, OUT> &out);

    M17::HardViterbi viterbi; ///< Convolutional decoder.
    Fich lastFich;            ///< FICH of the last frame decoded.
    callsign_t src;           ///< Source callsign.
    callsign_t dst;           ///< Destination.
    callsign_t down;          ///< DownLink callsign.
};

} // namespace YSF

#endif // YSF_FRAME_DECODER_H
