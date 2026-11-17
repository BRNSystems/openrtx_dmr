/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef YSF_FRAME_ENCODER_H
#define YSF_FRAME_ENCODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/M17/ConvolutionalEncoder.hpp"
#include "protocols/YSF/Constants.hpp"
#include "protocols/YSF/Fich.hpp"
#include <array>
#include <cstdint>

namespace YSF
{

/**
 * Builds the frames of a V/D mode 2 (DN) voice transmission: a header,
 * communications frames of five AMBE+2 frames each, and a terminator. The
 * callsigns go in the header and terminator, and in turn in the data channel
 * of the communications frames.
 */
class FrameEncoder
{
public:
    /**
     * Constructor.
     */
    FrameEncoder();

    /**
     * Destructor.
     */
    ~FrameEncoder();

    /**
     * Start a new transmission.
     *
     * @param source: own callsign, up to 10 characters.
     * @param destination: destination, up to 10 characters; "ALL" for a call
     * to everyone.
     * @param dgId: digital group ID, 0 for none.
     */
    void reset(const char *source, const char *destination, const uint8_t dgId);

    /**
     * Build the header frame.
     *
     * @param frame: destination.
     */
    void encodeHeader(frame_t &frame);

    /**
     * Build the next communications frame.
     *
     * @param frame: destination.
     * @param voice: the five AMBE+2 frames, in DMR air order.
     */
    void encodeVoice(frame_t &frame, const std::array<ambe_t, BLOCKS> &voice);

    /**
     * Build the terminator frame.
     *
     * @param frame: destination.
     */
    void encodeTerminator(frame_t &frame);

private:
    /**
     * Sync word and FICH of a frame.
     */
    void encodeStart(frame_t &frame, const FrameType type,
                     const uint8_t number);

    /**
     * The FICH: CRC, Golay(24,12) words, convolution and interleaving.
     */
    void encodeFich(frame_t &frame);

    /**
     * The callsigns of a header or terminator, over the whole payload.
     */
    void encodeHeaderData(frame_t &frame);

    /**
     * Ten bytes of the data channel, in the payload of a communications
     * frame.
     */
    void encodeDataChannel(frame_t &frame, const callsign_t &data);

    /**
     * Convolutional encoding with four tail bits, then interleaving of the
     * dibits over 20 rows.
     */
    template <size_t IN, size_t OUT>
    void encodeCoded(const std::array<uint8_t, IN> &in,
                     std::array<uint8_t, OUT> &out);

    M17::ConvolutionalEncoder encoder; ///< Convolutional encoder.
    Fich fich;                         ///< FICH of the frame being built.
    callsign_t source;                 ///< Own callsign, space padded.
    callsign_t destination;            ///< Destination, space padded.
    uint8_t frameNumber;               ///< Of the next communications frame.
};

} // namespace YSF

#endif // YSF_FRAME_ENCODER_H
