/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_APRS_H
#define OPMODE_APRS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/aprs_auto.h"
#include "core/aprs_digi.h"
#include "core/msg_delivery.h"
#include "protocols/data/ax25.h"
#ifdef CONFIG_PACKET_FAST
#include "protocols/data/Il2pReceiver.hpp"
#include "protocols/data/pocsag_modulator.h"
#endif

#include <cstddef>
#include <cstdint>
#include <memory>

/** One-shot APRS position transmitter using the current GPS fix. */
class OpMode_APRS : public OpMode
{
public:
    OpMode_APRS();
    ~OpMode_APRS() override;

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_APRS;
    }

#ifdef CONFIG_APRS_AUTO
    /**
     * When and why the next beacon goes out, whatever the mode in use. The
     * hold is that of the settings, the callsign and the position.
     */
    void beaconStatus(struct aprsBeaconStatus *status) const;
#endif

private:
    /**
     * Send the messenger's message, or the position.
     */
    bool startTx(bool message);

    /**
     * Send the position, as the PTT asks for.
     */
    bool startPosition();

    /**
     * Send a frame of this station.
     */
    bool startInformation(const struct ax25_path *path, const char *information,
                          const size_t length);
    bool transmitFrame();

    /**
     * Prepare the modulator for the frame, at the speed set.
     */
    bool startModulator();

    /**
     * Make TX_BLOCK_SAMPLES of the signal, fewer at its end.
     *
     * @return samples made.
     */
    size_t modulate(stream_sample_t *output);
#ifdef CONFIG_PACKET_FAST
    /**
     * Replace the frame by an IL2P packet and modulate it at 4800 baud.
     */
    bool startFast();
#endif
    void addErrorCorrection();
    void wrapFx25();
    void wrapIl2p();
    void sendKissFrame(rtxStatus_t *const status);
    void sendGameFrame(rtxStatus_t *const status);
#ifdef CONFIG_APRS_AUTO
    /**
     * Send an acknowledgement or a beacon that is due.
     */
    void sendAutomatic(rtxStatus_t *const status);
#endif
    /**
     * Give the next message its number.
     */
    void nextNumber();

    /**
     * Send the message again when it is due, or give it up.
     */
    void followMessage(rtxStatus_t *const status);

    /**
     * Take the acknowledgement of our message.
     *
     * @return true for any acknowledgement: it is no message to show.
     */
    bool receiveAck(rtxStatus_t *const status,
                    const struct ax25_address *source, const char *text);

    /**
     * Publish what became of the message, and let the UI go back to the
     * mode it was written in.
     */
    void deliveryDone(rtxStatus_t *const status, const uint8_t result);
    void updateTx(rtxStatus_t *const status);
    void stopTx();

    /**
     * Whether what is being sent has to stop: judged as it was let through.
     */
    bool txBlocked(const rtxStatus_t *const status) const;
    void finishTx(rtxStatus_t *const status);
#ifdef CONFIG_DATA_RX
    void newDecoder();
    void dropDecoder();
    bool startDecoder();
    /**
     * Process received samples.
     *
     * @return true if they end a frame, which is filled in.
     */
    bool decode(const dataBlock_t &block, struct ax25_address *destination,
                struct ax25_address *source, struct ax25_path *path,
                uint8_t *information, const size_t capacity, size_t *length);
    bool startRx();
    void updateRx(rtxStatus_t *const status);
    void reportStation(rtxStatus_t *const status,
                       const struct ax25_address *destination,
                       const struct ax25_address *source,
                       const uint8_t *information, size_t length);
    void receiveMessage(rtxStatus_t *const status,
                        const struct ax25_address *source,
                        const uint8_t *information, size_t length);
    void digipeat(rtxStatus_t *const status,
                  const struct ax25_address *destination,
                  const struct ax25_address *source, struct ax25_path *path,
                  const uint8_t *information, size_t length);
    void stopRx();
#endif

    static constexpr size_t TX_BLOCK_SAMPLES = 960U;
    static constexpr size_t TX_BUFFER_SAMPLES = 2U * TX_BLOCK_SAMPLES;
    static constexpr uint32_t TX_SAMPLE_RATE = 48000U;
    static constexpr size_t AX25_FRAME_CAPACITY = 512U;
    static constexpr size_t TX_PREAMBLE_FLAGS = 50U;

    struct ax25_modulator modulator;
#ifdef CONFIG_PACKET_FAST
    std::unique_ptr<struct pocsag_modulator> fastModulator; ///< 4800 baud
#endif
    std::unique_ptr<uint8_t[]> frame;
    std::unique_ptr<stream_sample_t[]> sampleBuffer;
    size_t frameBits;
    streamId txStream;
    pathId txPath;
    uint8_t flushBlocks;
    bool txRunning;
    bool messengerTx;
    bool gameTx;            ///< Sending a packet of a game
    bool replyTx;           ///< Sending an acknowledgement
    bool repeatTx;          ///< Sending the message again
    bool pttTx;             ///< Sending what the PTT asked for
    bool beaconTx = false;  ///< Sending a beacon by itself
    bool messageHeld;       ///< The UI waits for the message's end
    uint16_t messageNumber; ///< Of the last message, 0 before the first
    struct msgDelivery delivery = {}; ///< Of the last message
    bool encoderFinished;
    bool waitPttRelease;
#ifdef CONFIG_APRS_AUTO
    struct aprsAuto automatic = {}; ///< What is sent without PTT.
#endif
#ifdef CONFIG_DATA_RX
    /// AFSK decoder state, about 11 KB: on the heap while the mode is enabled
    std::unique_ptr<struct ax25_afsk_decoder> decoder;
#ifdef CONFIG_PACKET_FAST
    std::unique_ptr<Il2pReceiver> fastReceiver; ///< Instead, at 4800 baud
    bool rxFast = false;                        ///< It is the one in use
#endif
    struct aprs_digi digi; ///< Frames recently repeated.
    std::unique_ptr<stream_sample_t[]> rxBuffer;
    streamId rxStream;
    pathId rxPath;
#endif
};

#endif // OPMODE_APRS_H