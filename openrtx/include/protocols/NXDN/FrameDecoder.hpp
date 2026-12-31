/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NXDN_FRAMEDECODER_H
#define NXDN_FRAMEDECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/NXDN/Coding.hpp"
#include "protocols/NXDN/Constants.hpp"

namespace NXDN
{

/**
 * Who calls whom, of a VCALL message.
 */
struct Call {
    uint16_t source;      ///< Unit ID of the talker.
    uint16_t destination; ///< Unit or group ID.
    CallType type;        ///< Group, individual...
    Cipher cipher;        ///< Encryption of the voice.
    bool emergency;       ///< Emergency call.
    bool fullRate;        ///< Voice of 9600 bit/s full rate, not decoded.
};

/**
 * Decoder of received NXDN frames: what kind of frame it is, the messages of
 * its SACCH and FACCH1, and the voice.
 */
class FrameDecoder
{
public:
    /**
     * What a frame changed.
     */
    enum class Event : uint8_t {
        NONE, ///< Nothing, or a frame of another RAN.
        CALL, ///< Frame of a known voice call: see call() and voices().
        END,  ///< The call ended.
    };

    /**
     * Constructor.
     */
    FrameDecoder();

    /**
     * Destructor.
     */
    ~FrameDecoder();

    /**
     * Forget the call.
     */
    void reset();

    /**
     * Take a frame.
     *
     * @param frame: symbols from the demodulator, descrambled in place.
     * @param ran: RAN wanted, 0 for any.
     */
    Event decode(softFrame_t &frame, const uint8_t ran);

    /**
     * @return the call being received, valid after an Event::CALL.
     */
    const Call &call() const;

    /**
     * @return RAN last received, 0 to 63.
     */
    uint8_t ran() const;

    /**
     * @return voice frames in the last frame of a call: none if it is
     * encrypted or full rate.
     */
    size_t voices() const;

    /**
     * Get a voice frame of the last frame.
     *
     * @param index: below voices().
     * @param ambe: filled with the voice.
     */
    void voice(const size_t index, ambe_t &ambe) const;

private:
    /**
     * Read the LICH.
     *
     * @param symbols: its symbols, descrambled.
     * @return its 7 bits, negative if its parity is wrong or it stands for
     * no frame of a voice call.
     */
    static int readLich(const int8_t *symbols);

    /**
     * Take a quarter of a message from the SACCH of a superframe.
     *
     * @param part: SR information and 18 bits.
     * @return true if message is complete.
     */
    bool collect(const std::array<uint8_t, SACCH_BYTES> &part);

    /**
     * Take a layer 3 message.
     *
     * @param data: message, at least nine bytes.
     * @return what it changed.
     */
    Event takeMessage(const uint8_t *data);

    static constexpr uint8_t RAN_UNKNOWN = 0xFF;

    Coding coding;                         ///< Channel decoder.
    Call current;                          ///< Last VCALL.
    std::array<uint8_t, 9> message;        ///< Message of a superframe.
    std::array<const int8_t *, 4> voiceAt; ///< Voice in the last frame.
    size_t voiceNum;                       ///< Number of them.
    uint8_t parts;                         ///< Next quarter of message.
    uint8_t lastRan;                       ///< RAN_UNKNOWN before the first.
    bool inCall;                           ///< Current is valid.
};

} // namespace NXDN

#endif // NXDN_FRAMEDECODER_H
