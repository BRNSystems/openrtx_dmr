/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/dmr_codec.h"
#include "core/ambe.h"
#include "core/codec2_dmr.h"
#include "core/crc.h"
#include "core/rec_file.h"
#include "core/state.h"
#include "core/hostlink.h"
#include "protocols/data/dmr_data.h"
#include "protocols/data/dmr_lrrp.h"
#include "protocols/data/dmr_sms.h"
#include "protocols/data/dmr_udp.h"
#include "rtx/OpMode_DMR.hpp"
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif
#include <new>
#include <string.h>
#include <errno.h>

/*
 * Frames moved per update, between the codec and the link layer: more than
 * the 3 frames of one 60 ms burst, so the queues never fall behind.
 */
static constexpr int FRAMES_PER_UPDATE = 6;

/*
 * The PTT of a voice call: the key, the host link, or a recording sent
 * (core/recorder.h), which transmits like a held key.
 */
static bool voicePtt()
{
    bool ptt = platform_getPttStatus() || hostlink_ptt();
#ifdef CONFIG_VOICE_RECORDER
    ptt = ptt || recorder_sending();
#endif
    return ptt;
}

/*
 * Hand a voice frame to the voice recorder: an AMBE+2 frame whole, of a
 * DMR2 frame the Codec2 bytes without their CRC.
 */
static void recordFrame(const uint8_t mode, const uint8_t *frame,
                        const uint32_t src, const uint32_t dst,
                        const uint8_t flags)
{
#ifdef CONFIG_VOICE_RECORDER
    struct recCall call;

    memset(&call, 0, sizeof(call));
    call.srcId = src;
    call.dstId = dst;
    call.mode = mode;
    call.flags = flags;
    call.format = (mode == OPMODE_DMR2) ? REC_FORMAT_CODEC2 : REC_FORMAT_AMBE;
    recorder_frame(&call, frame);
#else
    (void)mode;
    (void)frame;
    (void)src;
    (void)dst;
    (void)flags;
#endif
}

/*
 * Move frames of the recording sent to the link layer, as many as it takes.
 * A DMR2 frame gets its CRC (core/codec2_dmr.h). Returns false at the end
 * of the recording.
 */
static bool sendRecording(const uint8_t mode)
{
#ifdef CONFIG_VOICE_RECORDER
    const size_t len = (mode == OPMODE_DMR2) ? CODEC2_DMR_CRC_BYTE :
                                               DMR_VOICE_FRAME_BYTES;
    uint8_t frame[DMR_VOICE_FRAME_BYTES];

    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        const int ret = recorder_txPeek(frame, len);
        if (ret == -EAGAIN)
            break;
        if (ret < 0)
            return false;

        if (mode == OPMODE_DMR2)
            frame[CODEC2_DMR_CRC_BYTE] = crc_itu8(frame, CODEC2_DMR_CRC_BYTE);
        if (dmr_pushTxFrame(frame) < 0)
            break;
        recorder_txDrop();
    }

    return recorder_sending();
#else
    (void)mode;
    return false;
#endif
}

/*
 * What a data transmission carries.
 */
enum dataTx {
    DATA_TX_NONE = 0,
    DATA_TX_ACK,      ///< Ack of a received text message.
    DATA_TX_MESSAGE,  ///< The messenger's text message.
    DATA_TX_HOST,     ///< A packet or bursts of the host link.
    DATA_TX_POSITION, ///< The GPS position, to the APRS gateway.
};

/*
 * Data state, allocated while the mode is enabled: the reassembly buffer and
 * the bursts being sent do not fit on the rtx thread stack.
 */
struct dmrDataBuffers {
    struct dmrDataRx rx;
    struct dmrDataPacket pkt; ///< Received packet, then the one to send.
    struct dmrSmsMessage msg; ///< Received message, then the one to send.
    uint8_t tx[DMR_DATA_MAX_BLOCKS][DMR_DATA_BLOCK_BYTES]; ///< Being sent.
    uint32_t lastSrc; ///< Last message received, to drop its repeats.
    uint32_t ackDst;  ///< Sender of the message to ack.
    uint16_t ipId;    ///< IPv4 identification of the next position report.
    uint8_t lastSeq;
    uint8_t ackSeq;
    uint8_t txSeq;        ///< Sequence number of the next message sent.
    uint8_t sending;      ///< enum dataTx, of the bursts being sent.
    uint8_t next;         ///< enum dataTx, of the bursts dataNext() built.
    bool ackPending;      ///< An ack is waiting for the link layer.
    bool requestPending;  ///< A messenger request is waiting for it.
    bool positionPending; ///< A position request is waiting for it.
    bool failed;          ///< The repeater did not answer.
};

/*
 * Copy a frame crossing the DMR chip to the host link spy, with the call
 * information already in s.
 */
static void spy(struct hostlinkSpy *s, const uint8_t *frame, const size_t len)
{
    s->len = len;
    memcpy(s->data, frame, len);
    hostlink_spy(s);
}

/*
 * Transmissions the messenger waits for: it learns their end through
 * smsTxGeneration.
 */
static bool isMessengerTx(const uint8_t kind)
{
    return (kind == DATA_TX_MESSAGE) || (kind == DATA_TX_POSITION);
}

/*
 * The GPS position, as LRRP sends it: the speed and the course are left out
 * when standing still, where the GPS course means nothing.
 *
 * @return false without a fix.
 */
static bool gpsPosition(struct dmrPosition *pos)
{
    const gps_t *gps = &state.gps_data;

    if ((gps->fix_quality == 0) || (gps->fix_type < FIX_TYPE_2D))
        return false;

    memset(pos, 0x00, sizeof(*pos));
    pos->latitude = gps->latitude;
    pos->longitude = gps->longitude;
    pos->speed = gps->speed;
    pos->course = DMR_LRRP_UNKNOWN;
    if ((gps->speed > 0) && (gps->tmg_true >= 0))
        pos->course = gps->tmg_true;

    // The GPS gives the year in two digits
    if (gps->timestamp.month != 0) {
        pos->year = 2000 + gps->timestamp.year;
        pos->month = gps->timestamp.month;
        pos->day = gps->timestamp.date;
        pos->hour = gps->timestamp.hour;
        pos->minute = gps->timestamp.minute;
        pos->second = gps->timestamp.second;
    }

    return true;
}

OpMode_DMR::OpMode_DMR() : OpMode_DMR(&ambe_ops, DMR_FID_ETSI)
{
}

OpMode_DMR::OpMode_DMR(const struct vocoder_ops *vocoder, const uint8_t fid)
    : data(nullptr)
    , vocoder(vocoder)
    , fid(fid)
    , callSeq(0)
    , rxAudioPath(-1)
    , txAudioPath(-1)
    , radioState(DMR_RADIO_RX)
    , linkOk(false)
    , codecOk(false)
    , transmitting(false)
    , txFromFile(false)
    , callActive(false)
    , rxSynced(false)
    , encoderStarts(0)
{
}

OpMode_DMR::~OpMode_DMR()
{
    disable();
}

void OpMode_DMR::enable()
{
    /*
     * No printf here or anywhere else in this OpMode, even in debug builds:
     * it runs on the rtx thread, whose 512 byte stack printf overflows. The
     * link layer's debug thread reports instead.
     */
    codecOk = (dmrCodec_init(vocoder) == 0);
    linkOk = (dmr_enable() == 0);

    // Value-initialised: no message, no request, reassembly reset
    data = new (std::nothrow) dmrDataBuffers();
    callSeq = 0; // dmr_enable() clears the call info
    radioState = DMR_RADIO_RX;
    transmitting = false;
    callActive = false;
    rxSynced = false;
}

void OpMode_DMR::disable()
{
    stopTxAudio();
    stopRxAudio();

    if (linkOk)
        dmr_disable();

    radio_disableRtx();
    dmrCodec_terminate();

    // The link layer is stopped: it no longer reads the bursts
    if (data != nullptr) {
        bool raw;
        bool hostPending = hostlink_takeDmrTx(&data->pkt, &raw);
        if (hostPending || (data->sending == DATA_TX_HOST))
            hostlink_dmrTxDone(-ECANCELED);
    }

    delete data;
    data = nullptr;

    linkOk = false;
    codecOk = false;
    transmitting = false;
    callActive = false;
    platform_ledOff(GREEN);
    platform_ledOff(RED);
}

void OpMode_DMR::update(rtxStatus_t *const status, const bool newCfg)
{
    if (linkOk == false) {
        sleepFor(0, 30);
        return;
    }

    if (newCfg || (status->opStatus == OFF))
        configure(status);

    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    followRadioState(status);
    txState(status);
    rxState(status);
    dataState(status);

    if (radioState == DMR_RADIO_TX)
        platform_ledOn(RED);
    else
        platform_ledOff(RED);

    // Green as in OpenGD77: on while locked on a DMR signal, off in TX
    bool receiving = (radioState != DMR_RADIO_TX) && (callActive || rxSynced);
    if (receiving)
        platform_ledOn(GREEN);
    else
        platform_ledOff(GREEN);

    sleepFor(0, 5);
}

bool OpMode_DMR::isOwnVoice(const uint8_t rxFid) const
{
    return rxFid != CODEC2_DMR_FID;
}

bool OpMode_DMR::rxSquelchOpen()
{
    return callActive;
}

void OpMode_DMR::configure(const rtxStatus_t *const status)
{
    struct dmrConfig cfg;

    cfg.ownId = status->dmrOwnId;
    cfg.dstId = status->dmrDstId;
    cfg.colorCode = status->dmrColorCode;
    cfg.timeslot = (status->dmrTimeslot == 2) ? 2 : 1;
    cfg.privateCall = status->dmrPrivate;
    cfg.repeater = (status->rxFrequency != status->txFrequency);
    cfg.tgFilter = status->dmrTgFilter;
    cfg.ccAny = status->dmrCcAny;
    cfg.micGain = status->dmrMicGain;
    cfg.rxGroupSize = 0;
    cfg.fid = fid;

    if (status->dmrRxGroup != NULL) {
        size_t size = status->dmrRxGroupSize;
        if (size > DMR_RX_GROUP_SIZE)
            size = DMR_RX_GROUP_SIZE;

        memcpy(cfg.rxGroup, status->dmrRxGroup, size * sizeof(uint32_t));
        cfg.rxGroupSize = size;
    }

    dmr_configure(&cfg);
}

void OpMode_DMR::followRadioState(rtxStatus_t *const status)
{
    enum dmrRadioState wanted = dmr_radioState();
    if (wanted == radioState)
        return;

    if ((wanted == DMR_RADIO_TX) && (status->txDisable == 0)) {
        radio_enableTx();
        dmr_armPa(true);
        status->opStatus = TX;
    } else {
        dmr_armPa(false);
        radio_enableRx();
        status->opStatus = RX;
    }

    radioState = wanted;
}

void OpMode_DMR::rxState(rtxStatus_t *const status)
{
    struct dmrCallInfo info;
    uint8_t frame[DMR_VOICE_FRAME_BYTES];

    dmr_getCallInfo(&info);
    status->dmrRxSrc = info.srcId;
    status->dmrRxDst = info.dstId;
    status->dmrRxActive = info.active;
    status->dmrRxCc = info.colorCode;
    status->dmrRxPrivate = info.privateCall;
    callActive = info.active;
    rxSynced = info.synced;
    status->rxActivity = info.active;

    /*
     * A new call: restart the decoder, which resets the vocoder state and
     * drops the audio still queued from the previous call (OpenGD77
     * codecInit() on every RX start). Restarted just below.
     */
    if (info.callSeq != callSeq) {
        callSeq = info.callSeq;
        if (transmitting == false)
            dmrCodec_stop();
    }

    // A call carrying another vocoder is shown, but not played
    bool play = info.active && isOwnVoice(info.fid);

    if (play && (transmitting == false) && codecOk) {
        if (audioPath_getStatus(rxAudioPath) != PATH_OPEN)
            rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_RX);

        if ((audioPath_getStatus(rxAudioPath) == PATH_OPEN)
            && (dmrCodec_running() == false))
            dmrCodec_startDecode(rxAudioPath);
    }

    struct hostlinkSpy spied;
    bool spying = hostlink_spyEnabled();
    if (spying) {
        spied.dir = HOSTLINK_SPY_RX;
        spied.kind = HOSTLINK_SPY_VOICE;
        spied.src = info.srcId;
        spied.dst = info.dstId;
        spied.fid = info.fid;
        spied.info = 0;
    }

    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmr_popRxFrame(frame) < 0)
            break;

        if (spying)
            spy(&spied, frame, DMR_VOICE_FRAME_BYTES);
        if (play && dmrCodec_running() && (transmitting == false))
            dmrCodec_pushFrame(frame);
        if (play && (transmitting == false))
            recordFrame(getID(), frame, info.srcId, info.dstId, REC_FLAG_RX);
    }

    // Call over and queued audio played: close the speaker path
    if ((play == false) && (transmitting == false) && (dmrCodec_queued() == 0))
        stopRxAudio();
}

void OpMode_DMR::txState(rtxStatus_t *const status)
{
    uint8_t frame[DMR_VOICE_FRAME_BYTES];
    bool ptt = voicePtt();
    bool canTx = codecOk && (status->txDisable == 0) && (status->dmrOwnId != 0);

    if (ptt && canTx && (transmitting == false) && (dmr_txActive() == false)) {
        stopRxAudio();
        // A recording sent needs neither the microphone nor the encoder
        txFromFile = !platform_getPttStatus() && !hostlink_ptt();
        if (txFromFile == false)
            txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        dmr_startTx();
        transmitting = true;
        encoderStarts = 0;
    }

    if (transmitting == false)
        return;

    if (txFromFile) {
        if ((sendRecording(getID()) == false) || dmr_txFailed()
            || (status->txDisable != 0)) {
            dmr_stopTx();
            transmitting = false;
            txFromFile = false;
        }
        return;
    }

    /*
     * Start the encoder once the link layer is transmitting: on radios where
     * the microphone comes over I2S, the HR_C6000 only clocks it after the
     * vocoder encode has been started. Retried if the stream fails to start.
     */
    if ((dmrCodec_running() == false) && (dmr_radioState() == DMR_RADIO_TX)
        && (audioPath_getStatus(txAudioPath) == PATH_OPEN)) {
        dmrCodec_startEncode(txAudioPath);
        encoderStarts++;
    }

    struct hostlinkSpy spied;
    bool spying = hostlink_spyEnabled();
    if (spying) {
        spied.dir = HOSTLINK_SPY_TX;
        spied.kind = HOSTLINK_SPY_VOICE;
        spied.src = status->dmrOwnId;
        spied.dst = status->dmrDstId;
        spied.fid = fid;
        spied.info = 0;
    }

    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmrCodec_popFrame(frame) < 0)
            break;

        if (spying)
            spy(&spied, frame, DMR_VOICE_FRAME_BYTES);
        dmr_pushTxFrame(frame);
        recordFrame(getID(), frame, status->dmrOwnId, status->dmrDstId,
                    REC_FLAG_TX);
    }

    if ((ptt == false) || dmr_txFailed() || (status->txDisable != 0)) {
        dmr_stopTx();
        stopTxAudio();
        transmitting = false;
    }
}

void OpMode_DMR::stopRxAudio()
{
    if (audioPath_getStatus(rxAudioPath) == PATH_CLOSED)
        return;

    dmrCodec_stop();
    audioPath_release(rxAudioPath);
    rxAudioPath = -1;
}

void OpMode_DMR::stopTxAudio()
{
    if (audioPath_getStatus(txAudioPath) == PATH_CLOSED)
        return;

    dmrCodec_stop();
    audioPath_release(txAudioPath);
    txAudioPath = -1;
}

void OpMode_DMR::dataState(rtxStatus_t *const status)
{
    bool requested = (status->smsTxRequest == SMS_TX_REQUEST_DMR);
    bool position = (status->smsTxRequest == SMS_TX_REQUEST_DMR_POSITION);
    if (requested || position)
        status->smsTxRequest = SMS_TX_REQUEST_NONE;

    // No buffers: the request ends at once
    if (data == nullptr) {
        if (requested || position)
            status->smsTxGeneration++;
        return;
    }

    data->requestPending = data->requestPending || requested;
    data->positionPending = data->positionPending || position;

    struct dmrDataBlock block;
    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmr_popRxData(&block) < 0)
            break;

        bool done = dmrData_rxBlock(&data->rx, &block, &data->pkt);

        if (hostlink_spyEnabled()) {
            struct hostlinkSpy spied;
            spied.dir = HOSTLINK_SPY_RX;
            spied.kind = HOSTLINK_SPY_DATA_BURST;
            spied.src = data->rx.src;
            spied.dst = data->rx.dst;
            spied.fid = 0;
            spied.info = block.type | (block.crcOk ? 0x00 : 0x80);
            spy(&spied, block.data, DMR_DATA_BLOCK_BYTES);
        }

        if (done)
            packetReceived(status);
    }

    dataSend(status);
}

void OpMode_DMR::dataSend(rtxStatus_t *const status)
{
    if (data->sending != DATA_TX_NONE) {
        if (dmr_txFailed()) {
            dmr_stopTx(); // The repeater did not answer
            data->failed = true;
        }
        if (dmr_txActive())
            return;

        if (isMessengerTx(data->sending))
            status->smsTxGeneration++;
        if (data->sending == DATA_TX_HOST)
            hostlink_dmrTxDone(data->failed ? -ETIMEDOUT : 0);
        data->sending = DATA_TX_NONE;
    }

    // Wait for the end of a voice transmission
    if (transmitting || dmr_txActive())
        return;

    int count = dataNext(status);
    if (count == 0)
        return;

    if ((count > 0) && (dmr_sendData(data->tx, count) == 0)) {
        data->sending = data->next;
        data->failed = false;

        if (hostlink_spyEnabled()) {
            struct hostlinkSpy spied;
            spied.dir = HOSTLINK_SPY_TX;
            spied.kind = HOSTLINK_SPY_DATA_BURST;
            spied.src = status->dmrOwnId;
            spied.dst = data->pkt.dst;
            spied.fid = 0;
            for (int i = 0; i < count; i++) {
                spied.info = (i == 0) ? DMR_DATA_HEADER : DMR_DATA_RATE12;
                spy(&spied, data->tx[i], DMR_DATA_BLOCK_BYTES);
            }
        }
        return;
    }

    // Not sent: the requester learns it at once
    if (isMessengerTx(data->next))
        status->smsTxGeneration++;
    if (data->next == DATA_TX_HOST)
        hostlink_dmrTxDone((count < 0) ? count : -EIO);
}

int OpMode_DMR::dataNext(const rtxStatus_t *const status)
{
    struct dmrDataPacket *pkt = &data->pkt;
    struct dmrSmsMessage *msg = &data->msg;
    bool raw = false;
    int ret = 0;

    memset(msg, 0x00, sizeof(*msg));
    msg->src = status->dmrOwnId;

    if (data->ackPending) {
        data->ackPending = false;
        data->next = DATA_TX_ACK;
        msg->dst = data->ackDst;
        msg->seq = data->ackSeq;
        msg->ack = true;
        ret = dmrSms_encode(msg, pkt);
    } else if (data->requestPending) {
        data->requestPending = false;
        data->next = DATA_TX_MESSAGE;
        msg->dst = state.dmrSmsDestination;
        msg->format = state.dmrSmsFormat;
        msg->seq = data->txSeq;
        strncpy(msg->text, state.dmrSmsText, DMR_SMS_TEXT_MAX);
        data->txSeq = (data->txSeq + 1) & 0x7F;
        ret = dmrSms_encode(msg, pkt);
    } else if (data->positionPending) {
        data->positionPending = false;
        data->next = DATA_TX_POSITION;
        ret = positionEncode(status, pkt);
    } else if (hostlink_takeDmrTx(pkt, &raw)) {
        data->next = DATA_TX_HOST;
        pkt->src = status->dmrOwnId;
    } else {
        return 0;
    }

    if ((status->txDisable != 0) || (status->dmrOwnId == 0))
        return -EPERM;
    if (ret < 0)
        return ret;

    if (raw) {
        memcpy(data->tx, pkt->data, pkt->len);
        return pkt->len / DMR_DATA_BLOCK_BYTES;
    }

    return dmrData_encode(pkt, data->tx);
}

void OpMode_DMR::packetReceived(rtxStatus_t *const status)
{
    // The PC gets every packet of the channel, and filters them itself
    hostlink_dmrRx(&data->pkt);

    if (dmrSms_decode(&data->pkt, &data->msg))
        smsReceived(status);
    else
        positionReceived(status);
}

void OpMode_DMR::smsReceived(rtxStatus_t *const status)
{
    const struct dmrSmsMessage *msg = &data->msg;

    // Ours repeated back by a repeater, others' messages, acks: dropped
    if ((msg->dst != status->dmrOwnId) || (msg->src == status->dmrOwnId)
        || msg->ack)
        return;

    // Only TMS has acks and sequence numbers
    if (msg->format == DMR_SMS_TMS) {
        if (msg->ackRequested) {
            data->ackDst = msg->src;
            data->ackSeq = msg->seq;
            data->ackPending = true;
        }

        // A sender that missed our ack sends the message again
        bool repeat = (msg->src == data->lastSrc)
                   && (msg->seq == data->lastSeq);
        data->lastSrc = msg->src;
        data->lastSeq = msg->seq;
        if (repeat)
            return;
    }

    status->smsRxSource = msg->src;
    status->smsRxDestination = msg->dst;
    status->smsRxTransport = sms_history_dmrTransport(msg->format);
    status->smsRxSourceCall[0] = '\0';
    status->smsRxDestinationCall[0] = '\0';
    strncpy(status->smsRxText, msg->text, sizeof(status->smsRxText) - 1);
    status->smsRxText[sizeof(status->smsRxText) - 1] = '\0';
    status->smsRxGeneration++;
}

int OpMode_DMR::positionEncode(const rtxStatus_t *const status,
                               struct dmrDataPacket *pkt)
{
    struct dmrPosition pos;
    uint32_t gateway = dmrLrrp_aprsGateway(status->dmrOwnId);

    if (gateway == 0)
        return -EINVAL;
    if (gpsPosition(&pos) == false)
        return -ENODATA;

    size_t len = dmrLrrp_encodeReport(&pos, pkt->data + DMR_UDP_HEADER_BYTES);
    dmrUdp_wrap(pkt, len, status->dmrOwnId, gateway, DMR_LRRP_PORT,
                data->ipId++);
    return 0;
}

void OpMode_DMR::positionReceived(rtxStatus_t *const status)
{
    const struct dmrDataPacket *pkt = &data->pkt;
    struct dmrPosition pos;
    const uint8_t *doc;
    uint16_t port;
    size_t len;

    if ((dmrUdp_unwrap(pkt, &port, &doc, &len) == false)
        || (port != DMR_LRRP_PORT))
        return;

    // Ours repeated back by a repeater: dropped
    if ((pkt->src == status->dmrOwnId)
        || (dmrLrrp_decodeReport(doc, len, &pos) == false))
        return;

    // Others' reports too: on simplex, those to an APRS gateway are heard
    status->smsRxSource = pkt->src;
    status->smsRxDestination = pkt->dst;
    status->smsRxTransport = SMS_TRANSPORT_DMR;
    status->smsRxSourceCall[0] = '\0';
    status->smsRxDestinationCall[0] = '\0';
    dmrLrrp_format(&pos, status->smsRxText, sizeof(status->smsRxText));
    status->smsRxGeneration++;
}
