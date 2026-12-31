/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_DMR_H
#define OPMODE_DMR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "interfaces/dmr.h"
#include "core/audio_path.h"
#include "core/vocoder.h"
#include "protocols/data/dmr_data.h"
#include "OpMode.hpp"
#include "core/dmr_call.h"

struct dmrDataBuffers;

/**
 * DMR voice operating mode. The DMR air interface is handled by the
 * platform's DMR link layer (interfaces/dmr.h), the vocoder by the DMR codec
 * thread (core/dmr_codec.h); this class connects the two to the audio paths
 * and the RF stage. Voice is AMBE+2, as in standard DMR; OpMode_DMR2 reuses
 * this class with Codec2. Data packets (protocols/data/dmr_data.h) are sent
 * and received in both: text messages for the messenger, and packets and
 * raw bursts of the host link (core/hostlink.h).
 */
class OpMode_DMR : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_DMR();

    /**
     * Destructor.
     */
    ~OpMode_DMR();

    /**
     * Enable the operating mode.
     */
    virtual void enable() override;

    /**
     * Disable the operating mode: radio, audio amplifier and microphone off.
     */
    virtual void disable() override;

    /**
     * Update the internal FSM.
     *
     * @param status: current RTX status.
     * @param newCfg: true if a new RTX configuration has been applied.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * @return OPMODE_DMR.
     */
    virtual opmode getID() override
    {
        return OPMODE_DMR;
    }

    /**
     * @return true while a voice call is being received.
     */
    virtual bool rxSquelchOpen() override;

protected:
    /**
     * Constructor for a DMR variant carrying another vocoder in the voice
     * frames, such as OpMode_DMR2.
     *
     * @param vocoder: vocoder carried in the voice frames.
     * @param fid: feature set ID sent in the link control of a call.
     */
    OpMode_DMR(const struct vocoder_ops *vocoder, const uint8_t fid);

    /**
     * Whether a received call carries this mode's vocoder, from the feature
     * set ID of its link control. Other calls are muted rather than played
     * as noise.
     *
     * @param rxFid: feature set ID of the received call.
     * @return true for any call but a DMR2 one.
     */
    virtual bool isOwnVoice(const uint8_t rxFid) const;

private:
    /**
     * Pass the channel parameters to the link layer.
     */
    void configure(const rtxStatus_t *const status);

    /**
     * Put the RF stage in the state requested by the link layer.
     */
    void followRadioState(rtxStatus_t *const status);

    /**
     * Receive side: forward voice frames to the decoder, open and close the
     * speaker path.
     */
    void rxState(rtxStatus_t *const status);

    /**
     * Transmit side: start and stop transmissions on PTT, forward encoded
     * frames to the link layer.
     */
    void txState(rtxStatus_t *const status);

    /**
     * Whether PTT may start a call now. A refused one stays refused until
     * PTT is released.
     */
    bool txAdmitted(const rtxStatus_t *const status);

    /**
     * Choose and publish whom PTT calls: the call heard last while it can be
     * answered, else the target of the configuration. Stays as it is during a
     * transmission, whatever configuration comes.
     */
    void chooseTarget(rtxStatus_t *const status);

    /**
     * Close the speaker path and stop the decoder.
     */
    void stopRxAudio();

    /**
     * Close the microphone path and stop the encoder.
     */
    void stopTxAudio();

    /**
     * Data: receive packets, send the messenger's message, the acks of the
     * received ones, position reports and the host link's packets.
     */
    void dataState(rtxStatus_t *const status);

    /**
     * Put the preamble of the setting before the bursts to send, unless they
     * answer something or data was on the air just now.
     */
    void addPreamble(const rtxStatus_t *const status);

    /**
     * Hand the next packet to the link layer, once it is free.
     */
    void dataSend(rtxStatus_t *const status);

    /**
     * Confirmed data: take the responses heard, and queue our answer to a
     * packet just received.
     */
    void confirmedState(rtxStatus_t *const status);

    /**
     * Publish what became of the messenger's message.
     *
     * @param result: enum sms_delivery.
     */
    void deliveryDone(rtxStatus_t *const status, const uint8_t result);

    /**
     * Whether the messenger's message is to be sent again now.
     */
    bool repeatDue(const rtxStatus_t *const status) const;

    /**
     * Copy the bursts being sent to the host link spy.
     */
    void spyBursts(const rtxStatus_t *const status);

    /**
     * Build the bursts of our answer, or of the next try of a confirmed
     * packet.
     *
     * @return as dataNext().
     */
    int confirmedNext(const rtxStatus_t *const status);

    /**
     * Build the bursts of the next packet to send.
     *
     * @return 1 when they are ready, 0 if nothing is waiting, or a negative
     * errno value.
     */
    int dataNext(const rtxStatus_t *const status);

    /**
     * Forward a packet just received, and read its text message.
     */
    void packetReceived(rtxStatus_t *const status);

    /**
     * Publish a message just received, and queue its ack.
     */
    void smsReceived(rtxStatus_t *const status);

    /**
     * Build the position report of the GPS fix, to BrandMeister's APRS
     * gateway of our DMR ID.
     *
     * @param status: current RTX status.
     * @param pkt: filled with the report.
     * @return 0, -ENODATA without a fix, or -EINVAL if our DMR ID has no
     * gateway.
     */
    int positionEncode(const rtxStatus_t *const status,
                       struct dmrDataPacket *pkt);

    /**
     * Publish the position of a packet just received, when it is an LRRP
     * location report.
     */
    void positionReceived(rtxStatus_t *const status);

    /**
     * Talker alias, call alert, radio check and emergency
     * (docs/specs/dmr-extras.md): take the alias LCs heard, the requests of
     * the UI and the settings, and hand the embedded signalling to send to
     * the link layer.
     */
    void extrasState(rtxStatus_t *const status);

    /**
     * Read a control signalling block just received.
     */
    void csbkReceived(rtxStatus_t *const status, const uint8_t *csbk);

    /**
     * Send the wake-up burst the roaming asked for, if the channel is quiet.
     *
     * @return true if it was handed to the link layer.
     */
    bool wakeSend(const rtxStatus_t *const status);

    /**
     * Send the next signalling CSBK, once the link layer is free.
     *
     * @return true if one was handed to it.
     */
    bool signalSend(rtxStatus_t *const status);

    /**
     * Publish a line of text in the received messages, with the sender.
     */
    void postEvent(rtxStatus_t *const status, const uint32_t src,
                   const char *prefix);

    struct dmrDataBuffers *data;       ///< Data state, while enabled.
    const struct vocoder_ops *vocoder; ///< Vocoder of this mode.
    const uint8_t fid;                 ///< Feature set ID sent in calls.
    struct dmrReply reply;             ///< The call heard last.
    struct dmrCallTarget target;       ///< Whom PTT calls.
    uint8_t targetKind;                ///< enum dmrTargetKind.
    uint32_t replyFrequency;           ///< Receive frequency it was heard on.
    uint8_t replySlot;                 ///< Timeslot it was heard on.
    uint32_t callSeq;                  ///< Last received call, see dmrCallInfo.
    pathId rxAudioPath;                ///< Speaker path, while receiving.
    pathId txAudioPath;                ///< Microphone path, while transmitting.
    enum dmrRadioState radioState;     ///< Current state of the RF stage.
    bool linkOk;                       ///< DMR link layer is running.
    bool codecOk;                      ///< Vocoder is available.
    bool transmitting;                 ///< PTT transmission in progress.
    bool txFromFile;                   ///< TX sends a recording, no mic.
    bool callActive;                   ///< Voice call being received.
    bool rxSynced;                     ///< Locked on a DMR signal.
    bool txRefused;                    ///< This press of PTT was refused.
    bool txTargetSet;                  ///< The link layer has a reply target.
    uint16_t encoderStarts;            ///< Encoder starts in this TX.
};

#endif // OPMODE_DMR_H
