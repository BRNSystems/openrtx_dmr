/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "protocols/M17/Datatypes.hpp"
#include "rtx/OpMode_M17.hpp"
#include "core/audio_codec.h"
#include "core/auto_tx.h"
#include "core/data_heard.h"
#include <errno.h>
#include <new>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include "core/game_link.h"
#include "core/dmr_net.h"
#include "core/net_air.h"
#include "core/hostlink.h"
#include "core/netbridge.h"
#include "core/xfer.h"
#include "protocols/data/dmr_udp.h"
#include "core/gps.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "core/rec_file.h"
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif

#ifdef PLATFORM_MOD17
#include "calibration/calibInfo_Mod17.h"
#include "interfaces/platform.h"

extern mod17Calib_t mod17CalData;
#endif

using namespace std;
using namespace M17;

static_assert(SmsPacket::TEXT_MAX == M17_SMS_TEXT_MAX,
              "The messenger and M17::SmsPacket must agree on text length");

#ifdef CONFIG_M17_DEST
// Stream frames of a command sent at once, by enum m17CmdLength
static constexpr uint8_t commandLengths[] = { 6, 12, 25, 25 };
#endif

#ifdef CONFIG_M17_BUSY_WAIT
// Longest wait for a free channel, ms, by enum m17BusyWait
static constexpr uint16_t busyWaitMs[] = { 0, 2000, 5000, 10000 };
#endif

static constexpr size_t C2_FRAME_BYTES = 8;  // Codec2 3200, 20 ms

#ifdef CONFIG_M17_IP
/*
 * Number of this radio in its address, 12.N: the DMR ID, 0 for none.
 */
static uint32_t netOwnId()
{
    const uint32_t id = state.settings.dmr_id;
    return (id <= 0xFFFFFF) ? id : 0;
}
#endif

/*
 * The PTT of live speech: the key, or the PC's over the host link. Not on a
 * channel the radio tuned to by itself.
 */
static bool livePtt(const rtxStatus_t *const status)
{
    if (status->pttLocked)
        return false;

#ifdef CONFIG_HOSTLINK
    return platform_getPttStatus() || hostlink_ptt();
#else
    return platform_getPttStatus();
#endif
}

/*
 * The PTT of a voice stream: the key, or a recording sent
 * (core/recorder.h), which transmits like a held key.
 */
static bool voicePtt(const rtxStatus_t *const status)
{
    if (status->pttLocked)
        return false;

#ifdef CONFIG_VOICE_RECORDER
    return livePtt(status) || recorder_sending();
#else
    return livePtt(status);
#endif
}

static bool recordingSendActive()
{
#ifdef CONFIG_VOICE_RECORDER
    return recorder_sending();
#else
    return false;
#endif
}

/*
 * Whether voicePtt() may not transmit now. The key held during a recording
 * sent is a PTT, not the recording.
 */
static bool voiceDisabled(const rtxStatus_t *const status)
{
    return rtx_txDisabledForFileSend(status, !livePtt(status)
                                                 && recordingSendActive());
}

/*
 * Two Codec2 frames of the recording sent. A frame not read yet is sent as
 * silence. Returns false at the end of the recording.
 */
static bool recordingFrames(uint8_t *data)
{
#ifdef CONFIG_VOICE_RECORDER
    bool more = true;

    for (size_t i = 0; i < 2; i++) {
        uint8_t *half = data + (i * C2_FRAME_BYTES);
        const int ret = recorder_txPeek(half, C2_FRAME_BYTES);
        if (ret == 0) {
            recorder_txDrop();
            continue;
        }
        memset(half, 0, C2_FRAME_BYTES);
        if (ret == -ENODATA)
            more = false;
    }

    return more && recorder_sending();
#else
    memset(data, 0, 2 * C2_FRAME_BYTES);
    return false;
#endif
}

/*
 * Hand stream frames to the voice recorder.
 */
static void recordFrames(const uint8_t *data, const char *callsign,
                         const uint8_t flags)
{
#ifdef CONFIG_VOICE_RECORDER
    struct recCall call;

    memset(&call, 0, sizeof(call));
    call.mode   = OPMODE_M17;
    call.flags  = flags;
    call.format = REC_FORMAT_CODEC2;
    strncpy(call.callsign, callsign, REC_CALLSIGN_SIZE);
    recorder_frame(&call, data);
    recorder_frame(&call, data + C2_FRAME_BYTES);
#else
    (void) data;
    (void) callsign;
    (void) flags;
#endif
}

OpMode_M17::OpMode_M17() : startRx(false), startTx(false), txFromFile(false),
                           locked(false),
                           dataValid(false), extendedCall(false),
                           invertTxPhase(false), invertRxPhase(false),
                           packetFrame(0), packetTx(false),
                           ownScreenTx(false), speech(Speech::NONE),
                           meshStatus(nullptr), meshTxPending(false), meshOwn(false)
{
    lastHeard[0] = '\0';
    #ifdef CONFIG_M17_BERT
    bertMode = M17_BERT_OFF;
    bertGen  = 0;
    bertTx   = false;
    #endif
    #ifdef CONFIG_M17_DEST
    nextDest[0]    = '\0';
    commandDest[0] = '\0';
    commandGen     = -1;
    commandFrames  = 0;
    commandPending = false;
    commandTx      = false;
    #endif
    #ifdef CONFIG_M17_BUSY_WAIT
    waitStart = 0;
    #endif
    #ifdef CONFIG_CHIP_MODEM_ONLY
    chipPath = true;
    #elif defined(CONFIG_CHIP_MODEM)
    chipPath = false;
    #endif
}

OpMode_M17::~OpMode_M17()
{
    disable();
}

void OpMode_M17::enable()
{
    codec_init();
    #ifdef CONFIG_M17_CHIP
    modulator.setChipPath(chipPath);
    demodulator.setChipPath(chipPath);
    #endif
    modulator.init();
    demodulator.init();
    locked       = false;
    dataValid    = false;
    extendedCall = false;
    startRx      = true;
    startTx      = false;
    packetTx     = false;
    ownScreenTx  = false;
    speech       = Speech::NONE;
    packet.reset(new (std::nothrow) Packet());
    #ifdef CONFIG_M17_FAST
    fast.reset(new (std::nothrow) FastLink());
    fastTx = nullptr;
    #endif
    #ifdef CONFIG_M17_IP
    net.reset(new (std::nothrow) struct dmrDataPacket);
    netReady  = false;
    netSource = NetSource::NONE;
    arq.reset(new (std::nothrow) ArqLink());
    arqTx     = ArqTx::NONE;
    arqAgain  = false;
    #endif

    static const struct mesh_ops meshOps = {
        meshOpSend, meshOpRandom, meshOpTxAllowed, meshOpDeliver,
    };
    const struct mesh_config meshConfig = { 0, false, false, MESH_TTL_DEFAULT };
    mesh.reset(new (std::nothrow) struct mesh);
    if(mesh)
        mesh_init(mesh.get(), &meshOps, this, &meshConfig);
    meshTxPending = false;

    #ifdef CONFIG_M17_BERT
    // Off until the first update says otherwise
    bertMode = M17_BERT_OFF;
    bertTx   = false;
    demodulator.setBert(false);
    decoder.enableBert(false);
    #endif
    #ifdef CONFIG_M17_DEST
    // A command given in another mode is not sent on entering this one
    commandGen     = -1;
    commandPending = false;
    commandTx      = false;
    #endif
    #ifdef CONFIG_M17_BUSY_WAIT
    waitStart = 0;
    #endif
}

void OpMode_M17::disable()
{
    startRx = false;
    startTx = false;
    packetTx = false;
    ownScreenTx = false;
    #ifdef CONFIG_M17_IP
    // Whoever waits for a packet taken learns it
    netDone(-ECANCELED);
    netReady = false;
    net.reset();
    arq.reset();
    arqTx = ArqTx::NONE;
    #endif
    packet.reset();
    #ifdef CONFIG_M17_FAST
    modulator.setFastShaper(nullptr);
    fast.reset();
    #endif
    speech = Speech::NONE;
    mesh.reset();
    rtx_ledOff(GREEN);
    rtx_ledOff(RED);
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    codec_terminate();
    radio_disableRtx();
    modulator.terminate();
    demodulator.terminate();
}

void OpMode_M17::speechBegin(const bool tx)
{
    if(speech != Speech::NONE)
        return;

    #ifdef CONFIG_M17_FAST
    fastTx = nullptr;
    modulator.setFastShaper(nullptr);
    fast.reset();
    #endif
    #ifdef CONFIG_M17_IP
    // A packet on its way is worth more than the margin its memory gives
    if(arq && !arq->sender.busy() && !arq->unpacking && !arqAgain)
        arq.reset();
    #endif

    if(tx)
        demodulator.terminate();
    else
        modulator.terminate();

    speech = tx ? Speech::TX : Speech::RX;
}

void OpMode_M17::speechEnd()
{
    if(speech == Speech::NONE)
        return;

    if(speech == Speech::TX)
        demodulator.init();
    else
        modulator.init();

    #ifdef CONFIG_M17_FAST
    fast.reset(new (std::nothrow) FastLink());
    #endif
    #ifdef CONFIG_M17_IP
    if(!arq)
        arq.reset(new (std::nothrow) ArqLink());
    #endif

    speech = Speech::NONE;
}

#ifdef CONFIG_M17_CHIP
void OpMode_M17::chipSettings(const rtxStatus_t *const status)
{
    const bool chip = (status->chipPath != 0);
    if ((chip != chipPath) && (status->opStatus != TX))
    {
        disable();
        chipPath = chip;
        enable();
    }

    if (chipPath == false)
        return;

    const hwInfo_t *hwinfo = platform_getHwInfo();
    const bool vhf = (status->rxFrequency <= (hwinfo->vhf_maxFreq * 1000000U));
    invertTxPhase = (status->chipTxInvert != 0);
    invertRxPhase = (vhf ? status->chipRxInvVhf : status->chipRxInvUhf) != 0;
    demodulator.setChipGain(status->chipRxGain);
}
#endif

void OpMode_M17::update(rtxStatus_t *const status, const bool newCfg)
{
    (void) newCfg;
    meshUpdate(status);
    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    //
    // Invert TX phase for all MDx models.
    // Invert RX phase for MD-3x0 VHF and MD-UV3x0 radios.
    //
    const hwInfo_t* hwinfo = platform_getHwInfo();
    invertTxPhase = true;
    if(hwinfo->vhf_band == 1)
        invertRxPhase = true;
    else
        invertRxPhase = false;
    #elif defined(PLATFORM_MOD17)
    //
    // Get phase inversion settings from calibration.
    //
    invertTxPhase = (mod17CalData.bb_tx_invert == 1) ? true : false;
    invertRxPhase = (mod17CalData.bb_rx_invert == 1) ? true : false;
    #elif defined(PLATFORM_CS7000) || defined(PLATFORM_CS7000P)
    invertTxPhase = true;
    #elif defined(PLATFORM_DM1701)
    invertTxPhase = true;
    invertRxPhase = true;
    #endif

    #ifdef CONFIG_M17_CHIP
    // The radio's own modem: inverted as set, by default not at all
    chipSettings(status);
    #endif

    #ifdef CONFIG_DEVIATION_SETTINGS
    modulator.setDeviation(status->m17DeviationHz);
    #endif

    #ifdef CONFIG_M17_BERT
    bertSettings(status);
    #endif
    #ifdef CONFIG_M17_DEST
    commandSettings(status);
    #endif

    // Main FSM logic
    switch(status->opStatus)
    {
        case OFF:
            offState(status);
            break;

        case RX:
            rxState(status);
            break;

        case TX:
            txState(status);
            break;

        default:
            break;
    }

    // Led control logic
    switch(status->opStatus)
    {
        case RX:

            if(dataValid)
                rtx_ledOn(GREEN);
            else
                rtx_ledOff(GREEN);
            break;

        case TX:
            rtx_ledOff(GREEN);
            rtx_ledOn(RED);
            break;

        default:
            rtx_ledOff(GREEN);
            rtx_ledOff(RED);
            break;
    }
}

void OpMode_M17::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    codec_stop(txAudioPath);
    audioPath_release(txAudioPath);
    speechEnd();

    if(status->pttLocked)
        dropPending(status);

    #ifdef CONFIG_M17_IP
    // An IP packet, already in place: before anything that builds another
    if(netReady)
    {
        netReady = false;
        startPacket("ALL");
        status->opStatus = TX;
        return;
    }
    #endif

    // The messenger's text, as a mesh message
    if(status->smsTxRequest == SMS_TX_REQUEST_M17_MESH)
    {
        status->smsTxRequest = SMS_TX_REQUEST_NONE;
        if(meshSendMessage(status) && startSms(status))
        {
            status->opStatus = TX;
            return;
        }

        status->smsTxGeneration++;
    }

    if(startGame(status))
    {
        status->opStatus = TX;
        return;
    }

    // The messenger's text message, or a mesh frame to send
    if(status->smsTxRequest == SMS_TX_REQUEST_M17)
    {
        status->smsTxRequest = SMS_TX_REQUEST_NONE;
        if(startSms(status))
        {
            status->opStatus = TX;
            return;
        }

        status->smsTxGeneration++;
    }

    #ifdef CONFIG_M17_DEST
    // A reflector command to send at once, never with TX disabled
    if(commandPending && !status->pttLocked)
    {
        commandPending = false;
        if(rtx_ownTxDisabled(status, false) == false)
        {
            commandTx = true;
            startTx   = true;
            status->opStatus = TX;
            return;
        }
    }
    #endif

    if(startRx)
    {
        status->opStatus = RX;
        return;
    }

    if(voicePtt(status) && !voiceDisabled(status))
    {
        startTx = true;
        #ifdef CONFIG_M17_BERT
        bertTx  = (bertMode == M17_BERT_TX);
        #endif
        status->opStatus = TX;
        return;
    }

    // Whatever brought the mode here may not be sent: listen again
    startRx = true;
}

void OpMode_M17::rxState(rtxStatus_t *const status)
{
    if(startRx)
    {
        demodulator.startBasebandSampling();

        radio_enableRx();

        startRx = false;
    }

    bool newData = demodulator.update(invertRxPhase);
    bool lock    = demodulator.isLocked();

    // Reset frame decoder when transitioning from unlocked to locked state.
    if((lock == true) && (locked == false))
    {
        // A new transmission opens its own audio path: end a held one
        codec_stop(rxAudioPath);
        audioPath_release(rxAudioPath);
        speechEnd();

        decoder.reset();
        if(packet)
            packet->reset();
        #ifdef CONFIG_M17_FAST
        if(fast)
            fast->shaper.reset();
        #endif
        locked = lock;
    }

    if(locked)
    {
        // Process new data
        if(newData)
        {
            auto& frame   = demodulator.getFrame();
            auto  type    = decoder.decodeFrame(frame,
                                                    demodulator.getSymbols());
            auto  lsf     = decoder.getLsf();
            status->lsfOk = lsf.valid();

            #ifdef CONFIG_M17_BERT
            if(type == FrameType::BERT)
                bert.check(decoder.getBertFrame(), decoder.getBertCorrected());
            #endif

            if(status->lsfOk)
            {
                dataValid = true;

                // Retrieve stream source and destination data
                Callsign dst = lsf.getDestination();
                Callsign src = lsf.getSource();
                strncpy(status->M17_dst, dst, 10);
                
                // Copy source callsign (may be overridden for extended callsigns)
                strncpy(status->M17_src, src, 10);

                // Retrieve extended callsign data
                streamType_t streamType = lsf.getType();

                if(streamType.fields.encType == ENCRYPTION_NONE)
                {
                    meta_t& meta = lsf.metadata();

                    switch(streamType.fields.encSubType)
                    {
                        case META_EXTD_CALLSIGN:
                        {
                            extendedCall = true;
                            Callsign exCall1(meta.extended_call_sign.call1);
                            Callsign exCall2(meta.extended_call_sign.call2);

                            // The source callsign only contains the last link when
                            // receiving extended callsign data: store the first
                            // extended callsign in M17_src.
                            strncpy(status->M17_src,  exCall1, 10);
                            strncpy(status->M17_refl, exCall2, 10);
                            strncpy(status->M17_link, src, 10);
                            break;
                        }
                        case META_TEXT:
                        {
                            metaText.addBlock(meta);
                            const char* txt = metaText.getText();
                            if(txt != nullptr)
                                strncpy(status->M17_meta_text, txt, sizeof(status->M17_meta_text) - 1);
                            break;
                        }
                        default:
                            // M17_src already set above
                            break;
                    }
                }
                // M17_src already set above for non-encrypted streams
                strncpy(lastHeard, status->M17_src, sizeof(lastHeard) - 1);
                lastHeard[sizeof(lastHeard) - 1] = '\0';

                // Check CAN on RX, if enabled.
                // If check is disabled, force match to true.
                bool canMatch =  (streamType.fields.CAN == status->can)
                              || (status->canRxEn == false);

                // Check if the destination callsign of the incoming transmission
                // matches with ours
                bool callMatch = (Callsign(status->source_address) == dst)
                               || dst.isSpecial();

                // Text messages and IP packets, in Packet Mode
                bool packetMode = (streamType.fields.dataMode == DATAMODE_PACKET);
                if((type == FrameType::PACKET) && packetMode && canMatch && callMatch
                   && packet)
                {
                    if(packetFrameReceived(streamType))
                        packetReceived(status, src, dst);
                }

                #ifdef CONFIG_M17_IP
                if((type == FrameType::LINK_SETUP) && packetMode && canMatch
                   && callMatch)
                    arqSetup(lsf);
                #endif

                #ifdef CONFIG_M17_FAST
                if((type == FrameType::LINK_SETUP) && packetMode
                   && (fastFormat(streamType) != nullptr))
                    demodulator.holdTiming();
                #endif

                // Open audio path only for a voice stream to us, on our CAN,
                // and only on a frame whose payload was decoded: a rejected
                // one repeats the previous, and before the first accepted
                // frame there is none to repeat.
                uint8_t pthSts = audioPath_getStatus(rxAudioPath);
                if((pthSts == PATH_CLOSED) && (canMatch == true) && (callMatch == true)
                   && (packetMode == false) && (type == FrameType::STREAM)
                   && decoder.streamFrameValid())
                {
                    rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);
                    pthSts = audioPath_getStatus(rxAudioPath);
                }

                // Extract audio data and sent it to codec
                if((type == FrameType::STREAM) && (pthSts == PATH_OPEN))
                {
                    // (re)start codec2 module if not already up
                    if(codec_running() == false)
                    {
                        speechBegin(false);
                        codec_startDecode(rxAudioPath);
                    }

                    StreamFrame sf = decoder.getStreamFrame();
                    codec_pushFrame(sf.data(),     false);
                    codec_pushFrame(sf.data() + 8, false);
                    const bool toUs = Callsign(status->source_address) == dst;
                    recordFrames(sf.data(), status->M17_src,
                                 REC_FLAG_RX | (toUs ? REC_FLAG_OWN : 0));
                }
            }
        }
    }

    locked = lock;
    status->rxActivity = locked;

    // A mesh frame whose time has come: through the request below
    if(mesh && !status->pttLocked && (mesh_poll(mesh.get(), getTick()) > 0))
    {
        autoTx_count(getTick());
        status->smsTxRequest = SMS_TX_REQUEST_M17;
    }

    // PTT, or a text message to send: through OFF to TX
    bool smsRequest = (status->smsTxRequest == SMS_TX_REQUEST_M17)
                   || (status->smsTxRequest == SMS_TX_REQUEST_M17_MESH);
    #ifdef CONFIG_M17_BUSY_WAIT
    if(smsRequest && waitForChannel(status, lock))
        smsRequest = false;
    #endif
    #ifdef CONFIG_M17_DEST
    smsRequest |= commandPending && !status->pttLocked;
    #endif
    if(gameLink_textPending() && !status->pttLocked
       && !rtx_txDisabledForFileSend(status, true)
       && (lock == false))
        smsRequest = true;
    #ifdef CONFIG_M17_IP
    arqUnpack();
    // An answer kept until the user's channel is back would come too late
    if(status->pttLocked)
    {
        if(arq)
            takeAnswer();
    }
    else if(!smsRequest && !voicePtt(status)
            && (arqPoll(status, lock) || ((lock == false) && takeNet(status))))
        smsRequest = netReady = true;
    #endif
    const bool ptt = voicePtt(status) && !voiceDisabled(status);
    if(ptt || smsRequest)
    {
        demodulator.stopBasebandSampling();
        locked = false;
        status->opStatus = OFF;
    }

    // Force invalidation of LSF data as soon as lock is lost (for whatever cause)
    if(locked == false)
    {
        status->lsfOk = false;
        dataValid     = false;
        extendedCall  = false;
        status->M17_meta_text[0] = '\0';
        status->M17_link[0] = '\0';
        status->M17_refl[0] = '\0';

        metaText.reset();

        // Let the codec play the audio already queued, unless leaving RX
        if((status->opStatus != RX) || codec_queueEmpty(rxAudioPath))
        {
            codec_stop(rxAudioPath);
            audioPath_release(rxAudioPath);
            speechEnd();
        }
    }
}

void OpMode_M17::txState(rtxStatus_t *const status)
{
    if(txFromFile && rtx_txDisabledForFileSend(status, true))
    {
        txFromFile = false;
        startRx = true;
        status->opStatus = OFF;
        return;
    }

    frame_t m17Frame;

    if(packetTx)
    {
        packetTxState(status);
        return;
    }

    #ifdef CONFIG_M17_BERT
    if(bertTx)
    {
        bertTxState(status);
        return;
    }
    #endif

    #ifdef CONFIG_M17_DEST
    if(commandTx)
    {
        commandTxState(status);
        return;
    }
    #endif

    if(startTx)
    {
        startTx = false;

        LinkSetupFrame lsf;

        lsf.clear();
        lsf.setSource(status->source_address);

        Callsign dst(status->destination_address);
        #ifdef CONFIG_M17_DEST
        // A command for the next transmission only
        if(nextDest[0] != '\0')
        {
            dst = Callsign(nextDest);
            nextDest[0] = '\0';
        }
        #endif
        if(!dst.isEmpty())
            lsf.setDestination(dst);

        streamType_t type;
        type.value           = 0;                   // Reserved bits too
        type.fields.dataMode = DATAMODE_STREAM;     // Stream
        type.fields.dataType = DATATYPE_VOICE;      // Voice data
        type.fields.CAN      = status->can;             // Channel access number

        lsf.setType(type);

        if(strlen(state.settings.M17_meta_text) > 0) {
            metaText.setText(state.settings.M17_meta_text);
            metaText.getNextBlock(lsf.metadata());
        }

        if(state.settings.gps_enabled) {
            lsf.setGnssData(&state.gps_data, GNSS_STATION_HANDHELD);
            gpsTimer = 0;
        }

        encoder.reset();
        encoder.encodeLsf(lsf, m17Frame);

        // A recording sent needs neither the microphone nor the encoder
        txFromFile = voicePtt(status) && !livePtt(status);
        if(!txFromFile)
        {
            speechBegin(true);
            txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
            codec_startEncode(txAudioPath);
        }
        radio_enableTx();

        modulator.invertPhase(invertTxPhase);
        modulator.start();
        modulator.sendPreamble();
        modulator.sendFrame(m17Frame);
    }
    payload_t dataFrame;
    bool      lastFrame = false;

    if(txFromFile)
    {
        lastFrame = !recordingFrames(dataFrame.data());
    }
    else
    {
        // Wait until there are 16 bytes of compressed speech, then send them
        codec_popFrame(dataFrame.data(),     true);
        codec_popFrame(dataFrame.data() + 8, true);
        lastFrame = !livePtt(status) || rtx_overDisabled(status);
        recordFrames(dataFrame.data(), state.settings.callsign, REC_FLAG_TX);
    }

    if(lastFrame)
    {
        startRx   = true;
        status->opStatus = OFF;
    }

    encoder.encodeStreamFrame(dataFrame, m17Frame, lastFrame);
    modulator.sendFrame(m17Frame);

    // After encoding a stream frame the encoder advances its LICH counter.
    // When it wraps back to zero a new superframe begins and the encoder
    // will accept an updated LSF.  Schedule the next meta-text block or
    // GPS update at this boundary so the new data is transmitted during
    // the upcoming superframe.
    if(encoder.superframeBoundary())
    {
        if(strlen(state.settings.M17_meta_text) > 0) {
            auto lsf = encoder.getCurrentLsf();
            metaText.getNextBlock(lsf.metadata());
            encoder.updateLsfData(lsf);
        }

        if(state.settings.gps_enabled) {
            gpsTimer++;

            if(gpsTimer >= GPS_UPDATE_TICKS) {
                auto lsf = encoder.getCurrentLsf();
                lsf.setGnssData(&state.gps_data, GNSS_STATION_HANDHELD);
                encoder.updateLsfData(lsf);
                gpsTimer = 0;
            }
        }
    }

    if(lastFrame)
    {
        encoder.encodeEotFrame(m17Frame);
        modulator.sendFrame(m17Frame);
        modulator.stop();
    }
}

bool OpMode_M17::startSms(rtxStatus_t *const status)
{
    if(rtx_ownTxDisabled(status, false) || !packet)
        return false;

    bool built = false;
#ifdef CONFIG_M17
    if(meshTxPending)
    {
        // A wrapped mesh frame, to everybody
        meshTxPending = false;
        built = SmsPacket::encode(meshTxText, *packet);
        if(built)
            startPacket("ALL");
    }
    else
    {
        built = SmsPacket::encode(state.m17SmsText, *packet);
        if(built)
            startPacket(state.m17SmsDestination);
    }
#endif
    // Built without the M17 mode there is no message to send
    return built;
}

void OpMode_M17::dropPending(rtxStatus_t *const status)
{
    if(meshTxPending)
    {
        meshTxPending = false;
        status->smsTxRequest = SMS_TX_REQUEST_NONE;
    }

    #ifdef CONFIG_M17_IP
    if(netReady)
    {
        netReady = false;
        endPacket(status, -EPERM);
    }
    #endif
}

void OpMode_M17::startPacket(const char *destination)
{
    packetDest  = M17::Callsign(destination);
    packetFrame = 0;
    packetTx    = true;
    startTx     = true;
}

bool OpMode_M17::startGame(rtxStatus_t *const status)
{
    char destination[GAME_PEER_SIZE];
    char text[GAME_LINK_TEXT_SIZE];

    // The screen of the game blocks the PTT, not the game
    if(status->pttLocked || rtx_txDisabledForFileSend(status, true) || !packet
       || !gameLink_takeText(destination, text)
       || !SmsPacket::encode(text, *packet))
        return false;

    startPacket((destination[0] == '\0') ? "ALL" : destination);
    ownScreenTx = true;
    return true;
}

bool OpMode_M17::packetBlocked(const rtxStatus_t *const status) const
{
    #ifdef CONFIG_M17_IP
    if((arqTx == ArqTx::ANSWER)
       || (net && (netSource != NetSource::NONE) && net->reply))
        return rtx_replyDisabled(status, ownScreenTx);
    #endif
    return rtx_ownTxDisabled(status, ownScreenTx);
}

void OpMode_M17::packetTxState(rtxStatus_t *const status)
{
    frame_t m17Frame;

    // TX disabled during the message, e.g. by a menu: stop now
    if(packetBlocked(status))
    {
        modulator.stop();
        radio_disableRtx();
        startTx = false;
        endPacket(status, -EPERM);
        return;
    }

    if(startTx)
    {
        startTx = false;

        LinkSetupFrame lsf;
        lsf.clear();
        lsf.setSource(status->source_address);

        if(!packetDest.isEmpty())
            lsf.setDestination(packetDest);

        // Packet Mode: the other TYPE bits are reserved
        streamType_t type;
        type.value           = 0;
        type.fields.dataMode = DATAMODE_PACKET;
        type.fields.CAN      = status->can;

        size_t preamble = 4;
        #ifdef CONFIG_M17_FAST
        preamble >>= status->m17Preamble;
        uint8_t speed = status->m17Speed;
        #ifdef CONFIG_M17_IP
        speed = netSpeed(speed);
        #endif
        startFast(speed);
        if(fastTx != nullptr)
            type.fields.speed = SPEED_BASE + speed;
        #endif
        #ifdef CONFIG_M17_IP
        if(arqTx != ArqTx::NONE)
        {
            if(type.fields.speed == 0)
                type.fields.speed = SPEED_BASE;
            arqStart(type.fields.speed - SPEED_BASE,
                     status->m17Speed == M17_SPEED_AUTO).store(lsf.metadata());
        }
        #endif
        lsf.setType(type);

        encoder.reset();
        encoder.encodeLsf(lsf, m17Frame);

        radio_enableTx();
        modulator.invertPhase(invertTxPhase);
        modulator.start();
        modulator.sendPreamble(false, preamble);
        modulator.sendFrame(m17Frame);
        return;
    }

    size_t index;
    #ifdef CONFIG_M17_FAST
    if(fastTx != nullptr)
    {
        if(nextFrame(index, fastTx->data))
        {
            #ifdef CONFIG_M17_IP
            if(arqTx != ArqTx::NONE)
                arq->sent.getChunk(index, fastTx->data, fast->chunk);
            else
            #endif
                packet->getChunk(index, fastTx->data, fast->chunk);
            fast->codec.encode(*fastTx, fast->chunk, fast->levels.data());
            fast->shaper.load(fast->levels.data());
            modulator.sendFastFrame();
            framesSent++;
            return;
        }

        fast->shaper.unload();
    }
    else
    #endif
    if(nextFrame(index, PacketFrame::DATA_SIZE))
    {
        PacketFrame data;
        #ifdef CONFIG_M17_IP
        if(arqTx != ArqTx::NONE)
            arq->sent.getFrame(index, data);
        else
        #endif
            packet->getFrame(index, data);
        encoder.encodePacketFrame(data, m17Frame);
        modulator.sendFrame(m17Frame);
        return;
    }

    encoder.encodeEotFrame(m17Frame);
    modulator.sendFrame(m17Frame);
    modulator.stop();

    endPacket(status, 0);
}

bool OpMode_M17::nextFrame(size_t &index, const size_t size)
{
    #ifdef CONFIG_M17_IP
    if(arqTx == ArqTx::ANSWER)
        return false;
    if(arqTx == ArqTx::DATA)
        return arq->sender.next(index);
    #endif

    bool more = packetFrame < packet->frames(size);
    #ifdef CONFIG_M17_FAST
    if(!more && (fastTx != nullptr))
        more = nextNet();
    #endif

    index = packetFrame++;
    return more;
}

void OpMode_M17::endPacket(rtxStatus_t *const status, const int result)
{
    packetTx    = false;
    ownScreenTx = false;
    startRx     = true;
    status->opStatus = OFF;

    #ifdef CONFIG_M17_IP
    const ArqTx kind = arqTx;
    arqTx = ArqTx::NONE;
    if(kind == ArqTx::ANSWER)
        return;

    // Its end comes with the answer
    if((kind == ArqTx::DATA) && (result == 0))
    {
        arq->sender.sent(getTick());
        return;
    }

    if(kind == ArqTx::DATA)
        arq->sender.abort();

    if((kind == ArqTx::DATA) || (netSource != NetSource::NONE))
    {
        netDone(result);
        return;
    }
    #endif
    (void) result;
    status->smsTxGeneration++;
}

bool OpMode_M17::packetFrameReceived(const streamType_t type)
{
    #ifdef CONFIG_M17_IP
    if((type.fields.speed >= SPEED_BASE) && arq && arq->receiving)
        return arqFrame(type);
    #endif

    #ifdef CONFIG_M17_FAST
    const FastFormat *format = fastFormat(type);
    if(format != nullptr)
    {
        uint32_t corrected;
        return fast && fastFrame(*format, fast->chunk, corrected)
            && packet->addChunk(fast->chunk, format->data);
    }
    #endif

    return packet->addFrame(decoder.getPacketFrame());
}

void OpMode_M17::packetReceived(rtxStatus_t *const status, const char *src,
                                const char *dst)
{
    if(sms.decode(*packet))
    {
        if(!meshReceive(sms.text()) && !gameLink_rxText(src, sms.text()))
            smsReceived(status, src, dst);
        return;
    }

    struct dataHeard heard = {};
    heard.kind = (packet->protocol() == PacketProtocol::IPV4) ? "ip" : "m17";
    heard.len  = packet->size();
    strncpy(heard.fromCall, src, sizeof(heard.fromCall) - 1);
    strncpy(heard.toCall, dst, sizeof(heard.toCall) - 1);
    dataHeard_note(&heard, packet->data());

    #ifdef CONFIG_M17_IP
    netReceived(packet->protocol(), packet->data(), packet->size());
    #endif
}

#ifdef CONFIG_M17_IP
void OpMode_M17::netReceived(const PacketProtocol protocol, const uint8_t *data,
                             const size_t len)
{
    if(!net)
        return;

    bool good = false;
    if(protocol == PacketProtocol::IPV4)
        good = dmrUdp_readIp(net.get(), data, len);
    else if(protocol == PacketProtocol::RAW)
        good = netPack_read(net.get(), data, len);
    if(!good)
        return;

    const uint32_t ownId = netOwnId();
    // The PC gets every packet of the channel, and filters them itself
    hostlink_dmrRx(net.get());
    #ifdef CONFIG_NET_SERVICES
    // One of the two: never two answers
    if(netAir_rx(net.get(), ownId) == false)
    #endif
        netbridge_rx(net.get(), ownId);
    xfer_rxPacket(net.get(), ownId);
    dmrNet_rx(net.get(), ownId, getTick());
}

bool OpMode_M17::takeNet(const rtxStatus_t *const status)
{
    const uint32_t ownId = netOwnId();
    bool raw = false;

    // A confirmed packet goes first until its end
    if(!net || !packet || (arq && (arq->sender.busy() || arqAgain)))
        return false;

    net->reply = false;
    if(hostlink_takeDmrTx(net.get(), &raw))
        netSource = NetSource::HOST;
    else if(netbridge_takeTx(net.get()))
        netSource = NetSource::BRIDGE;
    else if(xfer_takeTx(net.get()))
        netSource = NetSource::FILE;
    else if(dmrNet_takeTx(net.get(), ownId, getTick()))
        netSource = NetSource::TOOLS;
    else
        return false;

    // Not an IP packet by itself
    if(netSource == NetSource::FILE)
        xfer_toUdp(net.get(), ownId);

    // Their screens block the PTT, not what they send
    ownScreenTx = (netSource == NetSource::FILE)
               || (netSource == NetSource::TOOLS);
    int ret = 0;
    if(packetBlocked(status) || (ownId == 0))
        ret = -EPERM;
    else if(raw || (net->sap != DMR_SAP_IP)
            || !buildNet())
        ret = -EINVAL;

    if(ret == 0)
    {
        if(arq && (net->format == DMR_DATA_CONFIRMED) && !net->group)
        {
            arq->dst = net->dst;
            arqTx = ArqTx::DATA;
            arqFill();
        }
        return true;
    }

    ownScreenTx = false;
    netDone(ret);
    return false;
}

bool OpMode_M17::buildNet()
{
    size_t len = 0;

    // The tools and services say themselves which of the two IDs it is
    if(netSource != NetSource::TOOLS)
        net->src = netOwnId();
    if(arq)
        len = netPack_make(net.get(), state.settings.dmrUdpCompress,
                           arq->packed.data());
    if(len > 0)
        return packet->build(PacketProtocol::RAW, arq->packed.data(), len);

    return packet->build(PacketProtocol::IPV4, net->data, net->len);
}

void OpMode_M17::arqFill()
{
    LongPacket &sent = arq->sent;

    if((netSource != NetSource::BRIDGE) || !netbridge_takeMore(net.get()))
    {
        sent.build(packet->protocol(), packet->data(), packet->size());
        return;
    }

    // Taken before it is known to fit: at most as many as do
    size_t count = 1;
    Bundle::start(sent);
    Bundle::add(sent, *packet);
    while(buildNet() && Bundle::add(sent, *packet))
    {
        count++;
        if(!netbridge_takeMore(net.get()))
            return;
    }

    netbridge_keep(count);
}

void OpMode_M17::arqUnpack()
{
    // One at a time: the USB network has little room for them
    static constexpr long long INTERVAL_MS = 20;

    if(!arq || !arq->unpacking || (getTick() < arq->unpackAt))
        return;

    Bundle::Item item;
    arq->unpackAt  = getTick() + INTERVAL_MS;
    arq->unpacking = Bundle::next(arq->received, arq->unpackPos, item);
    if(arq->unpacking)
        netReceived(item.protocol, item.data, item.len);
}

uint8_t OpMode_M17::netSpeed(const uint8_t setting)
{
    if(arqTx == ArqTx::ANSWER)
        return M17_SPEED_NORMAL;

    // Lost frames go as the packet did: it is split for that speed
    if((arqTx == ArqTx::DATA) && arq->sender.busy())
        return arq->speed;

    if(setting != M17_SPEED_AUTO)
        return setting;
    if(!arq || (netSource == NetSource::NONE))
        return M17_SPEED_NORMAL;
    if(arqTx == ArqTx::DATA)
        return arq->control.pick(arq->dst, getTick());

    return net->group ? M17_SPEED_NORMAL
                      : arq->control.settled(net->dst, getTick());
}

void OpMode_M17::arqEnded(const uint8_t setting, const int result)
{
    if(setting == M17_SPEED_AUTO)
    {
        arq->control.report(arq->dst, static_cast< enum m17Speed >(arq->speed),
                            arq->total, arq->sender.firstLost(), getTick());

        if((result != 0) && (arq->speed != M17_SPEED_NORMAL))
        {
            arqAgain = true;
            return;
        }
    }

    netDone(result);
}

const ArqInfo &OpMode_M17::arqStart(const uint8_t speed, const bool automatic)
{
    if(arqTx == ArqTx::ANSWER)
        return arq->answer;

    if(arq->sender.busy() == false)
    {
        size_t size = PacketFrame::DATA_SIZE;
        #ifdef CONFIG_M17_FAST
        if(fastTx != nullptr)
            size = fastTx->data;
        #endif
        // A fast one that does not arrive soon goes slower instead
        const uint8_t tries = (automatic && (speed != M17_SPEED_NORMAL)) ?
                                  ArqSender::TRIES / 2 : ArqSender::TRIES;
        // What does not fit at this speed goes with the next one
        if(Bundle::is(arq->sent))
        {
            const size_t frames = (size == PacketFrame::DATA_SIZE) ?
                                      MAX_PACKET_FRAMES : ArqSender::MAX_FRAMES;
            netbridge_keep(Bundle::trim(arq->sent, frames * size));
        }

        arq->speed = speed;
        arq->total = arq->sent.frames(size);
        arq->sender.start(netOwnId(), arq->dst, arq->total, tries, getTick());
    }

    return arq->sender.begin();
}

void OpMode_M17::arqSetup(LinkSetupFrame &lsf)
{
    if(!arq)
        return;

    ArqInfo info;
    arq->receiving = false;
    if((lsf.getType().fields.speed < SPEED_BASE) || !info.load(lsf.metadata()))
        return;

    if(info.kind == ArqKind::ANSWER)
    {
        arq->sender.answer(info);
        return;
    }

    arq->receiving = true;
    if(arq->receiver.begin(info))
        arq->unpacking = false;
}

bool OpMode_M17::arqFrame(const streamType_t type)
{
    // Few right frames need more, few wrong ones less
    static constexpr uint32_t MAX_CORRECTED = 30;

    size_t size = PacketFrame::DATA_SIZE;
    uint32_t corrected = decoder.getPacketCorrected();
    #ifdef CONFIG_M17_FAST
    const FastFormat *format = fastFormat(type);
    if(format != nullptr)
    {
        size = format->data;
        if(!fastFrame(*format, arq->chunk, corrected))
            return false;
    }
    #else
    (void) type;
    #endif

    if(size == PacketFrame::DATA_SIZE)
        Packet::toChunk(decoder.getPacketFrame(), arq->chunk);

    size_t index;
    if((corrected > MAX_CORRECTED)
       || !arq->receiver.place(arq->chunk.counter, arq->chunk.last, index)
       || !arq->received.place(index, arq->chunk, size))
        return false;

    arq->receiver.add(index, corrected);
    if(arq->receiver.full() == false)
        return false;

    const bool good = arq->received.check();
    arq->receiver.checked(good);
    if(!good)
        return false;

    if(Bundle::is(arq->received))
    {
        arq->unpackPos = 0;
        arq->unpackAt  = 0;
        arq->unpacking = true;
        return false;
    }

    return packet->build(arq->received.protocol(), arq->received.data(),
                         arq->received.size());
}

bool OpMode_M17::takeAnswer()
{
    if(arq->receiver.takeAnswer(netOwnId(), arq->answer))
        return true;

    #ifdef CONFIG_NET_SERVICES
    // The services may have an ID of their own
    return arq->receiver.takeAnswer(netAir_id(), arq->answer);
    #else
    return false;
    #endif
}

bool OpMode_M17::arqPoll(const rtxStatus_t *const status, const bool lock)
{
    // The sender needs a moment to listen again
    static constexpr long long ANSWER_DELAY_MS = 100;

    if(!arq)
        return false;

    const long long now = getTick();
    int result;
    if(arq->sender.poll(now, result))
        arqEnded(status->m17Speed, result);

    if(lock)
    {
        arq->answerAt = now + ANSWER_DELAY_MS;
        return false;
    }

    if((now >= arq->answerAt)
       && takeAnswer()
       && state.settings.dmrDataAck && !rtx_replyDisabled(status, false)
       && autoTx_takeAnswer(now))
    {
        arqTx = ArqTx::ANSWER;
        return true;
    }

    if(!arq->sender.ready() && !arqAgain)
        return false;

    ownScreenTx = (netSource == NetSource::FILE)
               || (netSource == NetSource::TOOLS);
    if(packetBlocked(status))
    {
        ownScreenTx = false;
        arqAgain = false;
        arq->sender.abort();
        netDone(-EPERM);
        return false;
    }

    arqAgain = false;
    arqTx = ArqTx::DATA;
    return true;
}

#ifdef CONFIG_M17_FAST
const FastFormat *OpMode_M17::fastFormat(const streamType_t type)
{
    const int speed = type.fields.speed - SPEED_BASE;
    return (speed > 0) ? FastFormat::get(static_cast< enum m17Speed >(speed))
                       : nullptr;
}

void OpMode_M17::startFast(const uint8_t speed)
{
    fastTx     = nullptr;
    framesSent = 0;

    // Only what other makes of radios do not read anyway, and only through
    // the MCU: the radio's modem has one symbol rate
    bool possible = fast && (netSource != NetSource::NONE);
    #ifdef CONFIG_CHIP_MODEM
    possible = possible && !chipPath;
    #endif
    if(possible)
        fastTx = FastFormat::get(static_cast< enum m17Speed >(speed));

    if(fastTx != nullptr)
    {
        fast->shaper.reset();
        fast->shaper.setFormat(*fastTx);
    }

    modulator.setFastShaper((fastTx != nullptr) ? &fast->shaper : nullptr);
}

bool OpMode_M17::nextNet()
{
    // Two seconds: the other side wants to answer too
    static constexpr size_t MAX_FRAMES = 50;

    if(framesSent >= MAX_FRAMES)
        return false;

    // Of files, only those for many: single radios answer each piece
    if((netSource == NetSource::FILE) && net->group)
    {
        if(!xfer_takeTx(net.get()))
            return false;
        xfer_toUdp(net.get(), netOwnId());
    }
    else if((netSource != NetSource::BRIDGE) || !netbridge_takeNext(net.get()))
    {
        return false;
    }

    packetFrame = 0;
    return buildNet();
}

bool OpMode_M17::fastFrame(const FastFormat &format, PacketChunk &chunk,
                           uint32_t &corrected)
{
    if(!fast)
        return false;

    fast->shaper.setFormat(format);
    demodulator.getFrameBaseband(fast->baseband.data());
    if(!fast->shaper.find(fast->baseband.data(), fast->symbols.data()))
        return false;

    corrected = fast->codec.decode(format, fast->symbols.data(), chunk);
    return true;
}
#endif

void OpMode_M17::netDone(const int result)
{
    const NetSource source = netSource;
    netSource = NetSource::NONE;

    switch(source)
    {
        case NetSource::HOST:
            hostlink_dmrTxDone(result);
            break;

        case NetSource::BRIDGE:
            netbridge_txDone(result);
            break;

        case NetSource::FILE:
            if(result != 0)
                xfer_txFailed(result);
            break;

        default:
            break;
    }
}
#endif

void OpMode_M17::meshUpdate(rtxStatus_t *const status)
{
    meshStatus = status;
    if(!mesh)
        return;

    // The station ID is the own DMR ID; without one nothing is answered
    const uint32_t id = state.settings.dmr_id & MESH_ID_MAX;
    const struct mesh_config config = {
        id,
        (state.settings.meshRelay != 0) && (id != 0),
        (state.settings.meshAck != 0) && (id != 0),
        state.settings.meshTtl,
    };
    mesh_configure(mesh.get(), &config);
}

bool OpMode_M17::meshReceive(const char *text)
{
    uint8_t frame[MESH_WRAP_FRAME_MAX];

    if(strncmp(text, MESH_WRAP_PREFIX, 2) != 0)
        return false;

    // Heard on the air: nothing is relayed or answered with TX disabled
    const int length = mesh_unwrap(text, frame);
    if(mesh && (length > 0))
        mesh_receive(mesh.get(), frame, length, getTick());

    return true;
}

bool OpMode_M17::meshSendMessage(rtxStatus_t *const status)
{
#ifdef CONFIG_M17
    if(!mesh || rtx_ownTxDisabled(status, false))
        return false;

    // A recipient ID, or none for everybody
    char *end = nullptr;
    unsigned long id = strtoul(state.m17SmsDestination, &end, 10);
    const bool unicast = (end != state.m17SmsDestination) && (*end == '\0')
                      && (id > 0) && (id < MESH_BROADCAST);
    if(!unicast)
        id = MESH_BROADCAST;

    const size_t length = strnlen(state.m17SmsText, MESH_WRAP_TEXT_MAX);
    if(length == 0)
        return false;

    // Unicast asks an acknowledgement, which the other radio may refuse
    meshOwn = true;
    const int ret =
        mesh_send(mesh.get(), id, state.m17SmsText, length, unicast);
    meshOwn = false;
    return ret == 0;
#else
    (void) status;
    return false;
#endif
}

int OpMode_M17::meshOpSend(void *context, const uint8_t *data, size_t length)
{
    OpMode_M17 *self = static_cast<OpMode_M17 *>(context);

    if(self->meshTxPending)
        return -EBUSY;

    if(mesh_wrap(data, length, self->meshTxText) < 0)
        return -EINVAL;

    self->meshTxPending = true;
    return 0;
}

uint32_t OpMode_M17::meshOpRandom(void *context)
{
    (void) context;
    return static_cast<uint32_t>(rand()) ^ static_cast<uint32_t>(getTick());
}

bool OpMode_M17::meshOpTxAllowed(void *context)
{
    OpMode_M17 *self = static_cast<OpMode_M17 *>(context);
    const rtxStatus_t *status = self->meshStatus;

    // Never with TX disabled, over another message, or with a signal heard
    return (status != nullptr) && !rtx_ownTxDisabled(status, false)
        && (self->meshOwn || autoTx_left(getTick()))
        && !self->packetTx && !self->meshTxPending && !self->locked
        && (status->smsTxRequest == SMS_TX_REQUEST_NONE);
}

void OpMode_M17::meshOpDeliver(void *context, const struct mesh_frame *frame)
{
    OpMode_M17 *self = static_cast<OpMode_M17 *>(context);
    rtxStatus_t *status = self->meshStatus;
    char *text = status->smsRxText;
    const size_t size = sizeof(status->smsRxText);

    status->smsRxSource      = frame->source;
    status->smsRxDestination = frame->destination;
    status->smsRxTransport   = SMS_TRANSPORT_MESH;
    memset(status->smsRxSourceCall, 0, sizeof(status->smsRxSourceCall));
    memset(status->smsRxDestinationCall, 0,
           sizeof(status->smsRxDestinationCall));

    if(frame->flags & MESH_FLAG_ACK)
    {
        const unsigned acked = (frame->text[0] << 8) | frame->text[1];
        sniprintf(text, size, "ACK of #%u (%uh)", acked, frame->hops);
    }
    else
    {
        // Hops made: "(2h)" after the text, nothing for a direct message
        sniprintf(text, size, "%.*s", frame->length, (const char *) frame->text);
        if(frame->hops > 0)
        {
            const size_t used = strlen(text);
            sniprintf(text + used, size - used, " (%uh)", frame->hops);
        }
    }

    status->smsRxGeneration++;
}

void OpMode_M17::smsReceived(rtxStatus_t *const status, const char *src,
                             const char *dst)
{
    status->smsRxSource      = 0;
    status->smsRxDestination = 0;
    status->smsRxTransport   = SMS_TRANSPORT_M17;
    strncpy(status->smsRxSourceCall, src, sizeof(status->smsRxSourceCall) - 1);
    status->smsRxSourceCall[sizeof(status->smsRxSourceCall) - 1] = '\0';
    strncpy(status->smsRxDestinationCall, dst,
            sizeof(status->smsRxDestinationCall) - 1);
    status->smsRxDestinationCall[sizeof(status->smsRxDestinationCall) - 1] = '\0';
    strncpy(status->smsRxText, sms.text(), sizeof(status->smsRxText) - 1);
    status->smsRxText[sizeof(status->smsRxText) - 1] = '\0';
    status->smsRxGeneration++;
}

void OpMode_M17::getStatus(struct rtxM17Status *m17) const
{
    memset(m17, 0, sizeof(*m17));
    memcpy(m17->lastHeard, lastHeard, sizeof(m17->lastHeard));
    m17->lastHeard[sizeof(m17->lastHeard) - 1] = '\0';

    #ifdef CONFIG_M17_BERT
    m17->bertBits      = bert.bits();
    m17->bertErrors    = bert.errors();
    m17->bertCorrected = bert.corrected();
    m17->bertFrames    = bert.frames();
    m17->bertLocked    = bert.locked() ? 1 : 0;
    #endif
}

#ifdef CONFIG_M17_BERT
void OpMode_M17::bertSettings(const rtxStatus_t *const status)
{
    if(status->m17BertGen != bertGen)
    {
        bertGen = status->m17BertGen;
        bert.reset();
    }

    if(status->m17BertMode == bertMode)
        return;

    bertMode = status->m17BertMode;
    const bool on = (bertMode != M17_BERT_OFF);
    demodulator.setBert(on);
    decoder.enableBert(on);
}

void OpMode_M17::bertTxState(rtxStatus_t *const status)
{
    frame_t m17Frame;

    if(startTx)
    {
        startTx = false;

        radio_enableTx();
        modulator.invertPhase(invertTxPhase);
        modulator.start();
        modulator.sendPreamble(true);
    }

    bert_t bits;
    bert.generate(bits);
    encoder.encodeBertFrame(bits, m17Frame);
    modulator.sendFrame(m17Frame);

    if(livePtt(status) && (rtx_txDisabled(status) == false))
        return;

    encoder.encodeEotFrame(m17Frame);
    modulator.sendFrame(m17Frame);
    modulator.stop();

    bertTx  = false;
    startRx = true;
    status->opStatus = OFF;
}
#endif

#ifdef CONFIG_M17_DEST
void OpMode_M17::commandSettings(const rtxStatus_t *const status)
{
    if(status->m17CommandGen == commandGen)
        return;

    const bool first = (commandGen < 0);
    commandGen = status->m17CommandGen;
    if(first)
        return;

    char *dest = status->m17CommandNow ? commandDest : nextDest;
    strncpy(dest, status->m17Command, sizeof(nextDest) - 1);
    dest[sizeof(nextDest) - 1] = '\0';

    if(status->m17CommandNow)
    {
        commandFrames  = commandLengths[status->m17CommandLength];
        commandPending = true;
    }
}

void OpMode_M17::commandTxState(rtxStatus_t *const status)
{
    frame_t m17Frame;

    if(startTx)
    {
        startTx = false;

        LinkSetupFrame lsf;
        lsf.clear();
        lsf.setSource(status->source_address);
        lsf.setDestination(Callsign(commandDest));

        streamType_t type;
        type.value           = 0;
        type.fields.dataMode = DATAMODE_STREAM;
        type.fields.dataType = DATATYPE_VOICE;
        type.fields.CAN      = status->can;
        lsf.setType(type);

        encoder.reset();
        encoder.encodeLsf(lsf, m17Frame);

        radio_enableTx();
        modulator.invertPhase(invertTxPhase);
        modulator.start();
        modulator.sendPreamble();
        modulator.sendFrame(m17Frame);
        return;
    }

    // Silent stream frames, all zero, the last one marked
    payload_t silence;
    silence.fill(0);
    commandFrames--;
    const bool last = (commandFrames == 0)
                   || rtx_ownTxDisabled(status, false);
    encoder.encodeStreamFrame(silence, m17Frame, last);
    modulator.sendFrame(m17Frame);

    if(last == false)
        return;

    encoder.encodeEotFrame(m17Frame);
    modulator.sendFrame(m17Frame);
    modulator.stop();

    commandTx = false;
    startRx   = true;
    status->opStatus = OFF;
}
#endif

#ifdef CONFIG_M17_BUSY_WAIT
bool OpMode_M17::waitForChannel(const rtxStatus_t *const status,
                                const bool lock)
{
    const long long now = getTick();
    const uint16_t limit = busyWaitMs[status->m17BusyWait];
    const bool busy = lock || (rtx_getRssi() > rtx_squelchDbm(status));

    if(waitStart == 0)
        waitStart = now;

    if(busy && ((now - waitStart) < limit))
        return true;

    waitStart = 0;
    return false;
}
#endif

bool OpMode_M17::compareCallsigns(const std::string& localCs,
                                  const std::string& incomingCs)
{
    if((incomingCs == "ALL") || (incomingCs == "INFO") || (incomingCs == "ECHO"))
        return true;

    std::string truncatedLocal(localCs);
    std::string truncatedIncoming(incomingCs);

    int slashPos = localCs.find_first_of('/');
    if(slashPos <= 2)
        truncatedLocal = localCs.substr(slashPos + 1);

    slashPos = incomingCs.find_first_of('/');
    if(slashPos <= 2)
        truncatedIncoming = incomingCs.substr(slashPos + 1);

    if(truncatedLocal == truncatedIncoming)
        return true;

    return false;
}
