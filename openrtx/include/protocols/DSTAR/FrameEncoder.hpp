/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_FRAME_ENCODER_H
#define DSTAR_FRAME_ENCODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/DSTAR/Header.hpp"

namespace DSTAR
{

/**
 * Makes the bits of a transmission: start, header, frames of voice with the
 * message in their data, end.
 */
class FrameEncoder
{
public:
    static constexpr size_t START_BITS = BIT_SYNC_BITS + FRAME_SYNC_BITS
                                       + HEADER_BITS;

    /**
     * Constructor.
     */
    FrameEncoder();

    /**
     * Destructor.
     */
    ~FrameEncoder();

    /**
     * Start a transmission.
     *
     * @param header: who calls whom.
     * @param text: message, up to TEXT_LENGTH letters, "" for none.
     */
    void start(const Header &header, const char *text);

    /**
     * Start a transmission whose frames are not made here.
     *
     * @param header: as sent, the check included.
     */
    void start(const header_t &header);

    /**
     * @param place: 0 to START_BITS - 1.
     * @return a bit of the start.
     */
    bool startBit(const size_t place) const;

    /**
     * Make the next frame.
     *
     * @param voice: 20 ms of voice.
     * @param frame: filled, the first bit in bit 0.
     */
    void encodeNext(const voice_t &voice,
                    std::array<uint8_t, FRAME_BITS / 8> &frame);

    /**
     * @param place: 0 to LAST_BITS - 1.
     * @return a bit of the end, which follows a last voice frame.
     */
    static bool endBit(const size_t place);

private:
    /**
     * Make the data of the next frame.
     */
    void makeData(data_t &data) const;

    headerBits_t headerBits; ///< On the air.
    char message[TEXT_LENGTH];
    size_t place;            ///< Of the next frame after the data sync.
    bool hasText;            ///< There is a message.
};

} // namespace DSTAR

#endif // DSTAR_FRAME_ENCODER_H
