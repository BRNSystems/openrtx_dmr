/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NXDN_FRAMEENCODER_H
#define NXDN_FRAMEENCODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/NXDN/Constants.hpp"

namespace NXDN
{

/**
 * Encoder of the frames of a voice call on a conventional channel, TS 1-B
 * figure 4.1-7: header, superframes of voice, end.
 */
class FrameEncoder
{
public:
    /**
     * Voice call to send.
     */
    struct Config {
        uint16_t source;      ///< Own unit ID.
        uint16_t destination; ///< Unit or group ID.
        uint8_t ran;          ///< Radio access number, 0 to 63.
        Rate rate;            ///< Symbol rate.
        bool individual;      ///< The destination is a unit.
    };

    /**
     * Constructor.
     */
    FrameEncoder();

    /**
     * Destructor.
     */
    ~FrameEncoder();

    /**
     * Start a call.
     *
     * @param config: the call.
     */
    void start(const Config &config);

    /**
     * Encode the first frame, which says who calls.
     *
     * @param frame: filled with the frame.
     */
    void encodeHeader(frame_t &frame);

    /**
     * @return true if the next frame of the superframe takes voice. At 9600
     * bit/s every other one does not.
     */
    bool wantsVoice() const;

    /**
     * Encode the next frame of the call.
     *
     * @param frame: filled with the frame.
     * @param voice: four voice frames, unused without wantsVoice().
     */
    void encodeNext(frame_t &frame, const std::array<ambe_t, 4> &voice);

    /**
     * Encode the last frame.
     *
     * @param frame: filled with the frame.
     */
    void encodeEnd(frame_t &frame);

private:
    /**
     * Fill in all but the halves, and scramble the frame.
     *
     * @param usc: kind of SACCH.
     * @param facch: true if the halves are FACCH1.
     * @param sacch: SR information and message part.
     */
    static void finish(frame_t &frame, const Usc usc, const bool facch,
                       const std::array<uint8_t, SACCH_BYTES> &sacch);

    /**
     * Encode a frame with a message in both halves and an idle SACCH.
     */
    void encodeSingle(frame_t &frame, const facch_t &message) const;

    facch_t call;    ///< VCALL message.
    facch_t release; ///< TX_REL message.
    uint8_t ran;     ///< Radio access number.
    uint8_t part;    ///< Next frame of the superframe.
    Rate rate;       ///< Symbol rate.
};

} // namespace NXDN

#endif // NXDN_FRAMEENCODER_H
