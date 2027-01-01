/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/auto_tx.h"
#include "core/dmr_codec.h"
#include "core/ambe.h"
#include "core/codec2_dmr.h"
#include "core/crc.h"
#include "core/data_heard.h"
#include "core/rec_file.h"
#include "core/state.h"
#include "core/trace.h"
#include "core/dmr_net.h"
#include "core/position.h"
#include "core/msg_crypt.h"
#include "core/msg_delivery.h"
#include "core/net_air.h"
#include "core/game_link.h"
#include "core/hostlink.h"
#include "core/netbridge.h"
#include "protocols/data/dmr_alias.h"
#include "core/xfer.h"
#include "protocols/data/dmr_arq.h"
#include "protocols/data/dmr_data.h"
#include "protocols/data/dmr_gps_info.h"
#include "protocols/data/dmr_signal.h"
#include "protocols/data/dmr_lrrp.h"
#include "protocols/data/dmr_sms.h"
#include "protocols/data/dmr_udp.h"
#include "rtx/OpMode_DMR.hpp"
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif
#include <new>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

/*
 * Frames moved per update, between the codec and the link layer: more than
 * the 3 frames of one 60 ms burst, so the queues never fall behind.
 */
static constexpr int FRAMES_PER_UPDATE = 6;

/*
 * The PTT of a voice call: the key, the host link, or a recording sent
 * (core/recorder.h), which transmits like a held key. Nothing on a
 * channel the radio tuned to by itself.
 */
static bool voicePtt(const rtxStatus_t *const status)
{
    if (status->pttLocked)
        return false;

    bool ptt = platform_getPttStatus() || hostlink_ptt();
#ifdef CONFIG_VOICE_RECORDER
    ptt = ptt || recorder_sending();
#endif
    return ptt;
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
    DATA_TX_REPEAT,   ///< ... again, no acknowledgement came.
    DATA_TX_HOST,     ///< A packet or bursts of the host link.
    DATA_TX_POSITION, ///< The GPS position, to the APRS gateway.
    DATA_TX_SIGNAL,   ///< A signalling CSBK (docs/specs/dmr-extras.md).
    DATA_TX_WAKE,     ///< A wake-up burst (docs/specs/dmr-roaming.md).
    DATA_TX_XFER,     ///< A chunk or answer of a file transfer.
    DATA_TX_GAME,     ///< A packet of a game between radios.
    DATA_TX_NET,      ///< A ping of the network tools, or its answer.
    DATA_TX_RESPONSE, ///< Our answer to a confirmed packet.
    DATA_TX_ARQ,      ///< A try of the host link's confirmed packet.
};

/// Call alert, radio check and alarm sends, and the time between them.
static constexpr uint8_t ALERT_TRIES = 3;
static constexpr uint8_t ALARM_TRIES = 3;
static constexpr long long ALERT_RETRY_MS = 1500;
static constexpr long long ALARM_GAP_MS = 1000;
/// A repeater already on the air is heard within this time after a retune.
static constexpr long long WAKE_DELAY_MS = 200;
/// The position sent with a voice call is not older at its start.
static constexpr long long POSITION_AGE_MS = 2000;
/// One caller or alarm is shown once within this time.
static constexpr long long REPEAT_MS = 10000;
/// Confirmed data: the terminator of the sender goes before our answer.
static constexpr long long RESPONSE_DELAY_MS = 120;
/// ... and its last packet again within this time is a repeat.
static constexpr long long DATA_REPEAT_MS = 20000;
/// Receivers stay awake this long after data: no preamble is needed.
static constexpr long long DATA_AWAKE_MS = 3000;

/*
 * Data state, allocated while the mode is enabled: the reassembly buffer and
 * the bursts being sent do not fit on the rtx thread stack.
 */
struct dmrDataBuffers {
    struct dmrDataRx rx;
    struct dmrDataPacket pkt; ///< Received packet, then the one to send.
    struct dmrSmsMessage msg; ///< Received message, then the one to send.
    struct dmrArq arq;        ///< Confirmed packet of the host link.
    struct dmrDataResponse response; ///< Our answer to a confirmed packet.
    struct dmrDataBursts bursts;     ///< Built by dataNext(), in tx.
    struct msgDelivery delivery;     ///< Of the messenger's message.
    uint32_t deliveryDst;            ///< Whom it was sent to.
    uint8_t tx[DMR_DATA_TX_BYTES];   ///< Being sent.
    uint8_t *preamble;               ///< Its preamble, on the heap, or null.
    bool fromNet;                    ///< The PC packet is of USB Network.
    long long blockAt;               ///< When the last data burst came.
    long long sentAt;                ///< When the last data went out.
    long long confirmedAt;           ///< When the last confirmed packet came.
    long long responseAt;            ///< When our answer goes out.
    struct dmrAliasRx alias; ///< Talker alias of the call being received.
    struct dmrSignal reply;  ///< Answer waiting for the link layer.
    long long alertAt;       ///< When the call alert goes out again.
    long long checkAt;       ///< When the radio check goes out again.
    long long alarmAt;       ///< When the emergency alarm goes out again.
    long long shownAt;       ///< When lastShown was shown.
    long long wakeAt;        ///< When the wake-up burst goes out, 0: none.
    uint32_t alertTarget;    ///< Radio our call alert goes to.
    uint32_t checkTarget;    ///< Radio our radio check goes to.
    uint32_t alarmTarget;    ///< Talkgroup or radio of the alarm.
    uint32_t lastShown;      ///< Last signal shown, its kind and source.
    uint32_t lastSrc;        ///< Last message received, to drop its repeats.
    uint32_t judgedGen;      ///< Its smsRxGeneration, while it is judged.
    uint32_t ackDst;         ///< Sender of the message to ack.
    uint16_t ipId;    ///< IPv4 identification of the next position report.
    uint16_t lastCrc; ///< Of the text of that message.
    uint8_t lastSeq;
    uint8_t ackSeq;
    uint8_t txSeq;        ///< Sequence number of the next message sent.
    uint8_t deliverySeq;  ///< Sequence number it was sent with.
    uint8_t sending;      ///< enum dataTx, of the bursts being sent.
    uint8_t next;         ///< enum dataTx, of the bursts dataNext() built.
    bool txReply;         ///< What is sent answers something received.
    bool txOwnScreen;     ///< Its screen blocks the PTT, but not it.
    bool ackPending;      ///< An ack is waiting for the link layer.
    bool lastAck;         ///< The last message asks for one.
    bool lastTaken;       ///< It may get one: it is no old copy.
    bool requestPending;  ///< A messenger request is waiting for it.
    bool positionPending; ///< A position request is waiting for it.
    bool failed;          ///< The repeater did not answer.
    bool responsePending; ///< Our answer waits for responseAt.
    bool replyPending;    ///< An answer waits for the link layer.
    bool alarmGroup;      ///< The alarm target is a talkgroup.
    bool emergencyOn;     ///< Our emergency: the alarm sent, the call marked.
    bool emergencyShown;  ///< The emergency of the call received was shown.
    uint8_t alertTries;   ///< Call alert sends left.
    uint8_t checkTries;   ///< Radio check sends left.
    uint8_t alarmTries;   ///< Emergency alarm sends left.
    uint8_t aliasCount;   ///< LCs of the alias to send, 0 for none.
    uint8_t aliasLc[DMR_LC_ALIAS_MAX][DMR_LC_ALIAS_BYTES]; ///< Alias to send.
    char aliasCall[10];   ///< Callsign the alias LCs were built from.
    bool positionOn;      ///< The last of the LCs is the own position.
    long long positionAt; ///< When it was taken.
    bool extrasKnown;     ///< Extras were handed to the link layer once.
    bool extrasEmergency; ///< ... with the emergency bit.
    uint8_t csbk[DMR_CSBK_BYTES]; ///< Signalling block being sent.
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
 * Whether a text has to be decrypted: until then nobody knows if it is an old
 * copy, which gets no acknowledgement.
 */
static bool isEncrypted(const char *text)
{
#ifdef CONFIG_MSG_CRYPT
    return (state.settings.msgEncrypt != 0) && msgCrypt_isFrame(text);
#else
    (void)text;
    return false;
#endif
}

/*
 * Queue the ack of the last message, if it wants one and may get it.
 */
static void acknowledge(struct dmrDataBuffers *data)
{
    if (!data->lastAck || !data->lastTaken)
        return;

    data->ackDst = data->lastSrc;
    data->ackSeq = data->lastSeq;
    data->ackPending = true;
}

/*
 * See whether the UI thread, which decrypts, took the last message.
 */
static void pollJudgement(struct dmrDataBuffers *data)
{
#ifdef CONFIG_MSG_CRYPT
    if ((data->judgedGen == 0) || (state.smsTaken != data->judgedGen))
        return;

    data->judgedGen = 0;
    data->lastTaken = true;
    acknowledge(data);
#else
    (void)data;
#endif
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

/*
 * Take the next packet of the PC: from the host link, or from USB Network.
 */
static bool takePcTx(struct dmrDataBuffers *data, bool *raw)
{
    data->fromNet = false;
    if (hostlink_takeDmrTx(&data->pkt, raw))
        return true;

    data->fromNet = netbridge_takeTx(&data->pkt);
    return data->fromNet;
}

/*
 * Tell the one who gave the packet what became of it.
 */
static void pcTxDone(const struct dmrDataBuffers *data, const int result)
{
    if (data->fromNet)
        netbridge_txDone(result);
    else
        hostlink_dmrTxDone(result);
}

/*
 * Whether an ID is ours for data: also the second one of the services.
 */
static bool isOwnDataId(const uint32_t id, const rtxStatus_t *const status)
{
#ifdef CONFIG_NET_SERVICES
    if (netAir_isSecond(id))
        return true;
#endif
    return id == status->dmrOwnId;
}

OpMode_DMR::OpMode_DMR() : OpMode_DMR(&ambe_ops, DMR_FID_ETSI)
{
}

OpMode_DMR::OpMode_DMR(const struct vocoder_ops *vocoder, const uint8_t fid)
    : data(nullptr)
    , vocoder(vocoder)
    , fid(fid)
    , reply()
    , target()
    , targetKind(DMR_TARGET_CONTACT)
    , replyFrequency(0)
    , replySlot(0)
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
    , txRefused(false)
    , txTargetSet(false)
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
    txRefused = false;
    txTargetSet = false;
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
        if ((data->sending == DATA_TX_HOST) || dmrArq_busy(&data->arq))
            pcTxDone(data, -ECANCELED);
        if (hostPending)
            hostlink_dmrTxDone(-ECANCELED);
    }

    if (data != nullptr)
        free(data->preamble);
    delete data;
    data = nullptr;

    linkOk = false;
    codecOk = false;
    transmitting = false;
    callActive = false;
    rtx_ledOff(GREEN);
    rtx_ledOff(RED);
}

void OpMode_DMR::update(rtxStatus_t *const status, const bool newCfg)
{
    if (linkOk == false) {
        sleepFor(0, 30);
        return;
    }

    if (newCfg || (status->opStatus == OFF))
        configure(status);
    chooseTarget(status);

    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    followRadioState(status);
    txState(status);
    rxState(status);
    dataState(status);

    if (radioState == DMR_RADIO_TX)
        rtx_ledOn(RED);
    else
        rtx_ledOff(RED);

    // Green as in OpenGD77: on while locked on a DMR signal, off in TX
    bool receiving = (radioState != DMR_RADIO_TX) && (callActive || rxSynced);
    if (receiving)
        rtx_ledOn(GREEN);
    else
        rtx_ledOff(GREEN);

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
    // An answer goes to its own target, which the filter needs no other time
    cfg.dstId = txTargetSet ? target.id : status->dmrDstId;
    cfg.colorCode = status->dmrColorCode;
    cfg.timeslot = (status->dmrTimeslot == 2) ? 2 : 1;
    cfg.privateCall = txTargetSet ? target.privateCall :
                                    (bool)status->dmrPrivate;
    cfg.repeater = (status->rxFrequency != status->txFrequency);
    cfg.tgFilter = status->dmrTgFilter;
    cfg.ccAny = status->dmrCcAny || status->dmrCcFinder;
    cfg.anySlot = status->dmrAnySlot;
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

/*
 * Whether a TX inhibit blocks the data being sent, or about to be.
 */
static bool dataTxDisabled(const struct dmrDataBuffers *data,
                           const rtxStatus_t *status)
{
    return data->txReply
             ? rtx_replyDisabled(status, data->txOwnScreen)
             : rtx_ownTxDisabled(status, data->txOwnScreen);
}

void OpMode_DMR::followRadioState(rtxStatus_t *const status)
{
    enum dmrRadioState wanted = dmr_radioState();
    if (wanted == radioState)
        return;

    // Judged as when it was let through: an answer may go where a call may not
    const bool sendsData = (data != nullptr)
                        && (data->sending != DATA_TX_NONE);
    const bool blocked = sendsData
                           ? dataTxDisabled(data, status)
                           : rtx_txDisabledForFileSend(status,
                                                       recordingSendActive());

    if ((wanted == DMR_RADIO_TX) && (blocked == false)) {
        radio_enableTx();
        dmr_armPa(true);
        status->opStatus = TX;
        if (transmitting && !txFromFile)
            dmrCall_postTone(DMR_CALL_TONE_PERMIT, status->dmrTones);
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
    if (info.active) {
        dmrCall_heard(&reply, info.srcId, info.dstId, info.privateCall,
                      status->dmrOwnId, status->dmrReply, getTick());
        replyFrequency = status->rxFrequency;
        replySlot = status->dmrTimeslot;
    } else if (callActive && !transmitting) {
        dmrCall_postTone(DMR_CALL_TONE_END, status->dmrTones);
    }
    callActive = info.active;
    rxSynced = info.synced;
    status->rxActivity = info.active;
    status->dmrRxEmergency = info.active && info.emergency;
    status->dmrSeenCc = info.seenColorCode;
    status->dmrSeenCcValid = info.seenValid;

    /*
     * A new call: restart the decoder, which resets the vocoder state and
     * drops the audio still queued from the previous call (OpenGD77
     * codecInit() on every RX start). Restarted just below.
     */
    if (info.callSeq != callSeq) {
        callSeq = info.callSeq;
        if (transmitting == false)
            dmrCodec_stop();
        if (data != nullptr) {
            dmrAlias_reset(&data->alias);
            data->emergencyShown = false;
        }
        status->dmrRxAlias[0] = '\0';
        status->dmrRxPosition = 0;
    }

    if ((data != nullptr) && info.active && info.emergency
        && (data->emergencyShown == false)) {
        data->emergencyShown = true;
        postEvent(status, info.srcId, "EMERGENCY call ");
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

    const bool toUs = info.privateCall && (info.dstId == status->dmrOwnId);
    const uint8_t rxFlags = REC_FLAG_RX | (toUs ? REC_FLAG_OWN : 0)
                          | (info.privateCall ? REC_FLAG_PRIVATE : 0);

    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmr_popRxFrame(frame) < 0)
            break;

        if (spying)
            spy(&spied, frame, DMR_VOICE_FRAME_BYTES);
        if (play && dmrCodec_running() && (transmitting == false))
            dmrCodec_pushFrame(frame);
        if (play && (transmitting == false))
            recordFrame(getID(), frame, info.srcId, info.dstId, rxFlags);
    }

    // Call over and queued audio played: close the speaker path
    if ((play == false) && (transmitting == false) && (dmrCodec_queued() == 0))
        stopRxAudio();
}

void OpMode_DMR::chooseTarget(rtxStatus_t *const status)
{
    const long long now = getTick();

    if (txTargetSet && !transmitting && !dmr_txActive()) {
        txTargetSet = false;
        configure(status);
        dmrCall_extend(&reply, status->dmrReply, now);
    }

    if (!transmitting && !txTargetSet) {
        // Not on another channel, where dual watch may be looking
        const bool sameChannel = (replyFrequency == status->rxFrequency)
                              && (replySlot == status->dmrTimeslot);

        if (sameChannel && dmrCall_replying(&reply, now)) {
            target = reply.target;
            targetKind = DMR_TARGET_REPLY;
        } else {
            target.id = status->dmrDstId;
            target.privateCall = status->dmrPrivate;
            targetKind = status->dmrQuick ? DMR_TARGET_QUICK :
                                            DMR_TARGET_CONTACT;
        }
    }

    status->dmrCallId = target.id;
    status->dmrCallPrivate = target.privateCall;
    status->dmrCallKind = targetKind;
}

bool OpMode_DMR::txAdmitted(const rtxStatus_t *const status)
{
    if (txRefused)
        return false;

    const bool emergency = (data != nullptr) && data->emergencyOn;
    // Any signal above the squelch counts, unless the squelch is always open
    const rssi_t squelch = rtx_squelchDbm(status);
    const bool signal = rxSynced
                     || ((squelch > RSSI_SQL_MIN)
                         && (rtx_getRssi() >= squelch));
    if (emergency || dmrCall_admitted(status->dmrAdmit, callActive, signal))
        return true;

    // A recording waits for the channel instead
    if (platform_getPttStatus() || hostlink_ptt()) {
        txRefused = true;
        dmrCall_postTone(DMR_CALL_TONE_DENIED, status->dmrTones);
    }

    return false;
}

void OpMode_DMR::txState(rtxStatus_t *const status)
{
    uint8_t frame[DMR_VOICE_FRAME_BYTES];
    bool ptt = voicePtt(status);
    // The key held during a recording sent is a PTT, not the recording
    const bool live = platform_getPttStatus() || hostlink_ptt();
    bool canTx = codecOk
              && !rtx_txDisabledForFileSend(status, !live
                                                    && recordingSendActive())
              && (status->dmrOwnId != 0);

    if (ptt == false)
        txRefused = false;

    if (ptt && canTx && (transmitting == false) && (dmr_txActive() == false)
        && txAdmitted(status)) {
        stopRxAudio();
        if (targetKind == DMR_TARGET_REPLY) {
            txTargetSet = true;
            configure(status);
        }
        // A recording sent needs neither the microphone nor the encoder
        txFromFile = !live;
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
            || rtx_txDisabledForFileSend(status, recordingSendActive())) {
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
        spied.dst = status->dmrCallId;
        spied.fid = fid;
        spied.info = 0;
    }

    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmrCodec_popFrame(frame) < 0)
            break;

        if (spying)
            spy(&spied, frame, DMR_VOICE_FRAME_BYTES);
        dmr_pushTxFrame(frame);
        recordFrame(getID(), frame, status->dmrOwnId, status->dmrCallId,
                    REC_FLAG_TX);
    }

    if ((ptt == false) || dmr_txFailed() || rtx_txDisabled(status)) {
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
    extrasState(status);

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

    // The message before is not followed any longer
    if (requested)
        msgDelivery_start(
            &data->delivery,
            (state.dmrSmsFormat == DMR_SMS_TMS) ? status->smsTxTag : 0,
            state.settings.msgRepeat);

    data->requestPending = data->requestPending || requested;
    data->positionPending = data->positionPending || position;

    struct dmrDataBlock block;
    for (int i = 0; i < FRAMES_PER_UPDATE; i++) {
        if (dmr_popRxData(&block) < 0)
            break;

        bool done = false;
        if (block.type == DMR_DATA_CSBK) {
            csbkReceived(status, block.data);
        } else {
            data->blockAt = getTick();
            done = dmrData_rxBlock(&data->rx, &block, &data->pkt);
        }

        if (hostlink_spyEnabled()) {
            struct hostlinkSpy spied;
            spied.dir = HOSTLINK_SPY_RX;
            spied.kind = HOSTLINK_SPY_DATA_BURST;
            spied.src = data->rx.src;
            spied.dst = data->rx.dst;
            spied.fid = 0;
            spied.info = block.type | (block.crcOk ? 0x00 : 0x80);
            spy(&spied, block.data, dmr_blockBytes(block.type));
        }

        if (done)
            packetReceived(status);
    }

    // The last blocks of a confirmed packet were lost
    if (((getTick() - data->blockAt) > DMR_DATA_RX_TIMEOUT)
        && dmrData_rxTimeout(&data->rx, &data->pkt))
        packetReceived(status);

    confirmedState(status);
    pollJudgement(data);
    if (msgDelivery_poll(&data->delivery, getTick()) == MSG_DELIVERY_OVER)
        deliveryDone(status, SMS_DELIVERY_NO_ANSWER);
    dataSend(status);
}

void OpMode_DMR::deliveryDone(rtxStatus_t *const status, const uint8_t result)
{
    status->smsDeliveryTag = data->delivery.tag;
    status->smsDelivery = result;
}

bool OpMode_DMR::repeatDue(const rtxStatus_t *const status) const
{
    // The text is the messenger's: gone once it writes to somebody else
    return data->delivery.due && (data->deliveryDst == state.dmrSmsDestination)
        && (rtx_txDisabledForFileSend(status, true) == false)
        && rtx_channelQuiet();
}

void OpMode_DMR::confirmedState(rtxStatus_t *const status)
{
    struct dmrDataResponse rsp;
    const long long now = getTick();
    int result;

    if (dmrData_takeResponse(&data->rx, &rsp))
        dmrArq_response(&data->arq, &rsp);
    if (dmrArq_poll(&data->arq, now, &result))
        pcTxDone(data, result);

    if (dmrData_takeAnswer(&data->rx, &rsp) && isOwnDataId(rsp.src, status)) {
        trace_event("dmr ack %x on%u off%u%u%u", rsp.kind,
                    status->dmrDataAck, status->txDisable,
                    status->uiTxDisable, status->txRepliesOnly);
        if (status->dmrDataAck == 0)
            return;

        data->response = rsp;
        data->responseAt = now + RESPONSE_DELAY_MS;
        data->responsePending = true;
    }
}

void OpMode_DMR::spyBursts(const rtxStatus_t *const status)
{
    struct hostlinkSpy spied;
    const struct dmrDataBursts *bursts = &data->bursts;
    const uint8_t *payload = bursts->bytes;

    spied.dir = HOSTLINK_SPY_TX;
    spied.kind = HOSTLINK_SPY_DATA_BURST;
    spied.src = status->dmrOwnId;
    spied.dst = data->pkt.dst;
    spied.fid = 0;
    spied.info = DMR_DATA_HEADER;
    spy(&spied, payload, DMR_DATA_BLOCK_BYTES);
    payload += DMR_DATA_BLOCK_BYTES;

    spied.info = bursts->rate;
    for (uint8_t i = 0; i < bursts->blocks; i++) {
        spy(&spied, payload, dmr_blockBytes(bursts->rate));
        payload += dmr_blockBytes(bursts->rate);
    }
}

void OpMode_DMR::addPreamble(const rtxStatus_t *const status)
{
    struct dmrDataBursts *bursts = &data->bursts;
    const long long now = getTick();
    const uint8_t count = dmrSignal_preambles(status->dmrPreamble);
    const bool awake = ((now - data->blockAt) < DATA_AWAKE_MS)
                    || ((now - data->sentAt) < DATA_AWAKE_MS);

    bursts->preambles = 0;
    if ((count == 0) || data->txReply || awake)
        return;

    // Without memory the packet goes out alone
    free(data->preamble);
    data->preamble = (uint8_t *)malloc(count * DMR_CSBK_BYTES);
    if (data->preamble == nullptr)
        return;

    dmrSignal_preamble(bursts->bytes, bursts->blocks, count, data->preamble);
    bursts->preamble = data->preamble;
    bursts->preambles = count;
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
        if ((data->sending == DATA_TX_MESSAGE)
            || (data->sending == DATA_TX_REPEAT))
            msgDelivery_sent(&data->delivery, getTick());
        if (data->sending == DATA_TX_HOST)
            pcTxDone(data, data->failed ? -ETIMEDOUT : 0);
        if (data->sending == DATA_TX_ARQ) {
            dmrArq_sent(&data->arq, getTick());
            if (data->failed)
                dmrArq_abort(&data->arq, -ETIMEDOUT);
        }
        if ((data->failed == false) && (data->sending != DATA_TX_WAKE))
            data->sentAt = getTick();
        data->sending = DATA_TX_NONE;
        free(data->preamble);
        data->preamble = nullptr;
    }

    // Wait for the end of a voice transmission
    if (transmitting || dmr_txActive())
        return;

    if (status->pttLocked) {
        // Kept until the user's channel is back they would come too late
        data->responsePending = false;
        data->replyPending = false;
        data->ackPending = false;
        if (data->requestPending == false)
            return;
    } else if (wakeSend(status) || signalSend(status)) {
        return;
    }

    int ret = dataNext(status);
    if (ret == 0)
        return;

    if (ret > 0)
        addPreamble(status);

    if ((ret > 0) && (dmr_sendData(&data->bursts) == 0)) {
        data->sending = data->next;
        data->failed = false;

        if (hostlink_spyEnabled())
            spyBursts(status);
        return;
    }

    // Not sent: the requester learns it at once
    const int error = (ret < 0) ? ret : -EIO;
    if (isMessengerTx(data->next))
        status->smsTxGeneration++;
    if (data->next == DATA_TX_HOST)
        pcTxDone(data, error);
    if (data->next == DATA_TX_XFER)
        xfer_txFailed(error);
    if (data->next == DATA_TX_ARQ)
        dmrArq_abort(&data->arq, error);
}

int OpMode_DMR::confirmedNext(const rtxStatus_t *const status)
{
    struct dmrDataBursts *bursts = &data->bursts;
    int blocks;

    if (data->responsePending && (getTick() >= data->responseAt)) {
        data->responsePending = false;
        data->next = DATA_TX_RESPONSE;
        data->txReply = true;
        data->txOwnScreen = false;
        if (dataTxDisabled(data, status)
            || (autoTx_takeAnswer((uint32_t)getTick()) == false))
            return -EPERM;

        data->pkt.dst = data->response.dst;
        blocks = dmrData_encodeResponse(&data->response, data->tx);
        bursts->rate = DMR_DATA_RATE12;
        bursts->terminator = false;
    } else if (data->arq.state == DMR_ARQ_READY) {
        data->next = DATA_TX_ARQ;
        data->txReply = data->arq.pkt.reply;
        data->txOwnScreen = false;
        if (dataTxDisabled(data, status) || (status->dmrOwnId == 0))
            return -EPERM;

        data->pkt.dst = data->arq.pkt.dst;
        blocks = dmrArq_build(&data->arq, data->tx);
        bursts->rate = data->arq.pkt.rate;
        // Through a repeater nothing follows the blocks
        bursts->terminator = (status->rxFrequency == status->txFrequency);
    } else {
        return 0;
    }

    if (blocks < 0)
        return blocks;

    bursts->bytes = data->tx;
    bursts->blocks = blocks;
    return 1;
}

int OpMode_DMR::dataNext(const rtxStatus_t *const status)
{
    struct dmrDataPacket *pkt = &data->pkt;
    struct dmrSmsMessage *msg = &data->msg;
    bool raw = false;
    int ret = status->pttLocked ? 0 : confirmedNext(status);

    if (ret != 0)
        return ret;

    memset(msg, 0x00, sizeof(*msg));
    msg->src = status->dmrOwnId;
    pkt->reply = false;

    if (data->ackPending) {
        data->ackPending = false;
        data->next = DATA_TX_ACK;
        msg->dst = data->ackDst;
        msg->seq = data->ackSeq;
        msg->ack = true;
        ret = dmrSms_encode(msg, pkt);
    } else if (data->requestPending || repeatDue(status)) {
        data->next = data->requestPending ? DATA_TX_MESSAGE : DATA_TX_REPEAT;
        if (data->requestPending) {
            data->requestPending = false;
            data->deliveryDst = state.dmrSmsDestination;
            data->deliverySeq = data->txSeq;
            data->txSeq = (data->txSeq + 1) & 0x7F;
        }
        msg->dst = data->deliveryDst;
        msg->format = state.dmrSmsFormat;
        msg->seq = data->deliverySeq;
        msg->ackRequested = (data->delivery.tag != 0);
        strncpy(msg->text, state.dmrSmsText, DMR_SMS_TEXT_MAX);
        ret = dmrSms_encode(msg, pkt);
    } else if (data->positionPending) {
        data->positionPending = false;
        data->next = DATA_TX_POSITION;
        ret = positionEncode(status, pkt);
    } else if ((dmrArq_busy(&data->arq) == false)
               && takePcTx(data, &raw)) {
        data->next = DATA_TX_HOST;
        pkt->src = status->dmrOwnId;
        if (raw == false)
            dmrUdp_compress(pkt, status->dmrUdpCompress);
    } else if (xfer_takeTx(pkt)) {
        data->next = DATA_TX_XFER;
        pkt->src = status->dmrOwnId;
    } else if (gameLink_takeDmr(pkt, status->dmrOwnId, status->dmrDstId,
                                status->dmrPrivate)) {
        data->next = DATA_TX_GAME;
    } else if (dmrNet_takeTx(pkt, status->dmrOwnId, getTick())) {
        data->next = DATA_TX_NET;
    } else {
        return 0;
    }

    // Their screens block the PTT, not what they send
    data->txOwnScreen = (data->next == DATA_TX_XFER)
                     || (data->next == DATA_TX_REPEAT)
                     || (data->next == DATA_TX_GAME)
                     || (data->next == DATA_TX_NET);
    data->txReply = pkt->reply || (data->next == DATA_TX_ACK);
    if (dataTxDisabled(data, status) || (status->dmrOwnId == 0))
        return -EPERM;
    if (ret < 0)
        return ret;
    if ((data->next == DATA_TX_ACK)
        && (autoTx_take((uint32_t)getTick()) == false))
        return -EPERM;

    // Sent, and its answer awaited, by confirmedNext()
    if ((data->next == DATA_TX_HOST) && (pkt->format == DMR_DATA_CONFIRMED)) {
        ret = dmrArq_start(&data->arq, pkt, getTick());
        return (ret < 0) ? ret : confirmedNext(status);
    }

    if (raw) {
        memcpy(data->tx, pkt->data, pkt->len);
        ret = (pkt->len / DMR_DATA_BLOCK_BYTES) - 1;
    } else {
        ret = dmrData_encode(pkt, data->tx);
    }

    if (ret < 0)
        return ret;

    data->bursts.bytes = data->tx;
    data->bursts.blocks = ret;
    data->bursts.rate = pkt->rate;
    data->bursts.terminator = false;
    return 1;
}

/*
 * Keep a packet that is no text for the scripts.
 */
static void noteData(const struct dmrDataPacket *pkt)
{
    struct dataHeard heard = {};

    heard.kind = (pkt->sap == DMR_SAP_IP) ? "ip" : "dmr";
    heard.from = pkt->src;
    heard.to = pkt->dst;
    heard.len = pkt->len;
    dataHeard_note(&heard, pkt->data);
}

void OpMode_DMR::packetReceived(rtxStatus_t *const status)
{
    // The sender missed our answer: it is only answered again
    if (data->pkt.format == DMR_DATA_CONFIRMED) {
        const long long now = getTick();
        const bool repeat = data->rx.repeat
                         && ((now - data->confirmedAt) < DATA_REPEAT_MS);
        data->confirmedAt = now;
        if (repeat)
            return;
    }

    // The rest of the firmware and the PC know full headers only
    dmrUdp_expand(&data->pkt);

    // The PC gets every packet of the channel, and filters them itself
    hostlink_dmrRx(&data->pkt);
#ifdef CONFIG_NET_SERVICES
    // One of the two: never two answers
    if (netAir_rx(&data->pkt, status->dmrOwnId) == false)
#endif
        netbridge_rx(&data->pkt, status->dmrOwnId);
    xfer_rxPacket(&data->pkt, status->dmrOwnId);
    gameLink_rxDmr(&data->pkt, status->dmrOwnId);
    dmrNet_rx(&data->pkt, status->dmrOwnId, getTick());

    if (dmrSms_decode(&data->pkt, &data->msg)) {
        smsReceived(status);
        return;
    }

    noteData(&data->pkt);
    positionReceived(status);
}

void OpMode_DMR::smsReceived(rtxStatus_t *const status)
{
    const struct dmrSmsMessage *msg = &data->msg;

    if (msg->ack && (msg->dst == status->dmrOwnId)
        && (msg->src == data->deliveryDst) && (msg->seq == data->deliverySeq)
        && msgDelivery_confirm(&data->delivery))
        deliveryDone(status, SMS_DELIVERY_CONFIRMED);

    // Ours repeated back by a repeater, others' messages, acks: dropped
    if ((msg->dst != status->dmrOwnId) || (msg->src == status->dmrOwnId)
        || msg->ack)
        return;

    // Only TMS has acks and sequence numbers
    if (msg->format == DMR_SMS_TMS) {
        // A sender that missed our ack sends the message again. One that was
        // restarted begins with the same numbers, but with another text.
        const uint16_t crc = crc_ccitt(msg->text, strlen(msg->text));
        const bool repeat = (msg->src == data->lastSrc)
                         && (msg->seq == data->lastSeq)
                         && (crc == data->lastCrc);
        data->lastAck = msg->ackRequested;
        if (repeat) {
            acknowledge(data);
            return;
        }

        data->lastSrc = msg->src;
        data->lastSeq = msg->seq;
        data->lastCrc = crc;
        data->lastTaken = !isEncrypted(msg->text);
        data->judgedGen = data->lastTaken ? 0 : (status->smsRxGeneration + 1);
        acknowledge(data);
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

/*
 * Write a number in decimal after the text, within size.
 */
static void appendNumber(char *text, const size_t size, uint32_t value)
{
    char digits[11];
    size_t count = 0;
    size_t len = strlen(text);

    do {
        digits[count++] = '0' + (value % 10);
        value /= 10;
    } while ((value != 0) && (count < sizeof(digits)));

    while ((count != 0) && ((len + 1) < size))
        text[len++] = digits[--count];
    text[len] = '\0';
}

void OpMode_DMR::postEvent(rtxStatus_t *const status, const uint32_t src,
                           const char *prefix)
{
    char *text = status->smsRxText;
    const size_t size = sizeof(status->smsRxText);

    strncpy(text, prefix, size - 1);
    text[size - 1] = '\0';
    appendNumber(text, size, src);

    status->smsRxSource = src;
    status->smsRxDestination = status->dmrOwnId;
    status->smsRxTransport = SMS_TRANSPORT_DMR;
    status->smsRxSourceCall[0] = '\0';
    status->smsRxDestinationCall[0] = '\0';
    status->smsRxGeneration++;
}

/*
 * A call alert, a radio check or an alarm heard shows once for a source within
 * REPEAT_MS: a caller repeats until it hears the answer. Each kind by itself:
 * an alarm after a call alert is news.
 */
static bool isRepeat(struct dmrDataBuffers *data, const struct dmrSignal &sig)
{
    const uint32_t key = (static_cast< uint32_t >(sig.kind) << 24) | sig.src;
    const long long now = getTick();
    const bool repeat = (key == data->lastShown)
                     && ((now - data->shownAt) < REPEAT_MS);

    data->lastShown = key;
    data->shownAt = now;
    return repeat;
}

/*
 * The target of a call alert or a radio check: the channel's contact if it
 * is a private call, else the destination of the messenger.
 */
static uint32_t signalTarget(const rtxStatus_t *const status)
{
    return status->dmrPrivate ? status->dmrDstId : state.dmrSmsDestination;
}

static bool isOurAlarmTarget(const rtxStatus_t *const status,
                             const struct dmrSignal *sig)
{
    if ((sig->dst == status->dmrOwnId) || (sig->dst == DMR_ALL_CALL)
        || (sig->dst == status->dmrDstId))
        return true;

    for (size_t i = 0; i < status->dmrRxGroupSize; i++) {
        if (status->dmrRxGroup[i] == sig->dst)
            return true;
    }

    return false;
}

void OpMode_DMR::csbkReceived(rtxStatus_t *const status, const uint8_t *csbk)
{
    struct dmrSignal sig;

    if (dmrSignal_decode(csbk, &sig) == false)
        return;

    // Ours repeated back by a repeater
    if ((sig.src == status->dmrOwnId) && (sig.kind != DMR_SIGNAL_RADIO_CHECK_ACK))
        return;

    switch (sig.kind) {
        case DMR_SIGNAL_CALL_ALERT:
            if (sig.dst != status->dmrOwnId)
                break;
            if (isRepeat(data, sig) == false)
                postEvent(status, sig.src, "Call alert from ");
            if (status->dmrAlertAck && (data->replyPending == false)) {
                data->reply = { sig.dst, sig.src, DMR_SIGNAL_CALL_ALERT_ACK,
                                sig.fid, false };
                data->replyPending = true;
            }
            break;

        case DMR_SIGNAL_CALL_ALERT_ACK:
            if ((sig.dst == status->dmrOwnId) && (data->alertTries != 0)
                && (sig.src == data->alertTarget)) {
                data->alertTries = 0;
                postEvent(status, sig.src, "Call alert answered by ");
            }
            break;

        case DMR_SIGNAL_RADIO_CHECK:
            if (sig.dst != status->dmrOwnId)
                break;
            if (isRepeat(data, sig) == false)
                postEvent(status, sig.src, "Radio check from ");
            if (status->dmrCheckReply && (data->replyPending == false)) {
                // The answer keeps the request's order: checker, us
                data->reply = { sig.src, sig.dst,
                                DMR_SIGNAL_RADIO_CHECK_ACK, sig.fid, false };
                data->replyPending = true;
            }
            break;

        case DMR_SIGNAL_RADIO_CHECK_ACK:
            // The answer: the checker (us) first, the checked radio second
            if ((sig.src == status->dmrOwnId) && (data->checkTarget != 0)
                && (sig.dst == data->checkTarget)) {
                data->checkTarget = 0;
                data->checkTries = 0;
                postEvent(status, sig.dst, "Radio check: on air ");
            }
            break;

        case DMR_SIGNAL_EMERGENCY_ALARM:
            if (isOurAlarmTarget(status, &sig)
                && (isRepeat(data, sig) == false))
                postEvent(status, sig.src, "EMERGENCY alarm ");
            break;

        default:
            break;
    }
}

bool OpMode_DMR::wakeSend(const rtxStatus_t *const status)
{
    if ((data->wakeAt == 0) || (getTick() < data->wakeAt))
        return false;

    // Asked for by a main screen that blocks the PTT meanwhile
    data->wakeAt = 0;
    data->txReply = false;
    data->txOwnScreen = true;
    if (dataTxDisabled(data, status) || (status->dmrOwnId == 0) || rxSynced
        || (rtx_channelQuiet() == false) || (dmr_wake() < 0))
        return false;

    data->sending = DATA_TX_WAKE;
    data->failed = false;
    return true;
}

bool OpMode_DMR::signalSend(rtxStatus_t *const status)
{
    struct dmrSignal sig = {};
    const long long now = getTick();

    data->txReply = data->replyPending;
    data->txOwnScreen = false;
    if (dataTxDisabled(data, status) || (status->dmrOwnId == 0))
        return false;

    if (data->replyPending) {
        sig = data->reply;
        data->replyPending = false;
        if (autoTx_take((uint32_t)now) == false)
            return false;
    } else if ((data->alarmTries != 0) && (now >= data->alarmAt)) {
        sig = { status->dmrOwnId, data->alarmTarget,
                DMR_SIGNAL_EMERGENCY_ALARM, 0x10, data->alarmGroup };
        data->alarmTries--;
        data->alarmAt = now + ALARM_GAP_MS;
    } else if ((data->alertTries != 0) && (now >= data->alertAt)) {
        sig = { status->dmrOwnId, data->alertTarget, DMR_SIGNAL_CALL_ALERT,
                0, false };
        data->alertTries--;
        data->alertAt = now + ALERT_RETRY_MS;
    } else if ((data->checkTries != 0) && (now >= data->checkAt)) {
        sig = { status->dmrOwnId, data->checkTarget, DMR_SIGNAL_RADIO_CHECK,
                0, false };
        data->checkTries--;
        data->checkAt = now + ALERT_RETRY_MS;
    } else {
        return false;
    }

    if ((dmrSignal_encode(&sig, data->csbk) < 0)
        || (dmr_sendCsbk(data->csbk) < 0))
        return false;

    data->sending = DATA_TX_SIGNAL;
    data->failed = false;
    return true;
}

/*
 * The requests of the UI: a call alert, a radio check, the emergency key.
 */
static void takeRequests(struct dmrDataBuffers *data, rtxStatus_t *status)
{
    const uint8_t request = status->smsTxRequest;
    const uint32_t target = signalTarget(status);

    switch (request) {
        case SMS_TX_REQUEST_DMR_CALL_ALERT:
            if (target != 0) {
                data->alertTarget = target;
                data->alertTries = ALERT_TRIES;
                data->alertAt = 0;
            }
            break;

        case SMS_TX_REQUEST_DMR_RADIO_CHECK:
            if (target != 0) {
                data->checkTarget = target;
                data->checkTries = ALERT_TRIES;
                data->checkAt = 0;
            }
            break;

        case SMS_TX_REQUEST_DMR_WAKE:
            data->wakeAt = getTick() + WAKE_DELAY_MS;
            break;
        case SMS_TX_REQUEST_DMR_EMERGENCY:
            if (status->dmrEmergencyMode == DMR_EMERGENCY_OFF)
                break;
            // A second press ends it
            data->emergencyOn = (data->emergencyOn == false);
            if (data->emergencyOn) {
                data->alarmTarget = status->dmrDstId;
                data->alarmGroup = (status->dmrPrivate == 0);
                data->alarmTries = ALARM_TRIES;
                data->alarmAt = 0;
            } else {
                data->alarmTries = 0;
            }
            break;

        default:
            return;
    }

    status->smsTxRequest = SMS_TX_REQUEST_NONE;
}

/*
 * The embedded signalling of the next calls: the alias of the callsign, and
 * the emergency bit. Handed to the link layer between transmissions only,
 * when it is not reading it.
 */
void OpMode_DMR::extrasState(rtxStatus_t *const status)
{
    if (data == nullptr)
        return;

    // The emergency of an alarm only mode is not carried by the calls
    if (status->dmrEmergencyMode == DMR_EMERGENCY_OFF)
        data->emergencyOn = false;
    takeRequests(data, status);
    status->dmrEmergencyOn = data->emergencyOn;

    // Alias LCs heard
    uint8_t lc[DMR_LC_ALIAS_BYTES];
    while (dmr_popRxAlias(lc) == 0) {
        if (dmrAlias_rxLc(&data->alias, lc)) {
            strncpy(status->dmrRxAlias, data->alias.text,
                    sizeof(status->dmrRxAlias) - 1);
            status->dmrRxAlias[sizeof(status->dmrRxAlias) - 1] = '\0';
        }

        struct dmrGpsInfo info;
        if (dmrGpsInfo_decode(lc, &info)) {
            status->dmrRxLatitude = info.latitude;
            status->dmrRxLongitude = info.longitude;
            status->dmrRxPosition = 1;
        }
    }

    if (transmitting || dmr_txActive())
        return;

    const bool markCalls = data->emergencyOn
                        && (status->dmrEmergencyMode
                            == DMR_EMERGENCY_ALARM_CALL);
    const char *call = state.settings.callsign;
    const bool aliasWanted = status->dmrAliasTx && (call[0] != '\0');
    const bool aliasStale = aliasWanted
                         && (strncmp(call, data->aliasCall,
                                     sizeof(data->aliasCall)) != 0);

    struct position here;
    const bool position = state.settings.dmrPositionTx
                       && (position_toSend(&here, &state.gps_data,
                                           &state.settings)
                           != POSITION_NONE);
    const long long now = getTick();
    const bool positionStale = position
                            && ((now - data->positionAt) >= POSITION_AGE_MS);
    if (data->extrasKnown && (aliasStale == false) && !positionStale
        && (position == data->positionOn)
        && ((aliasWanted != false) == (data->aliasCount != 0))
        && (markCalls == data->extrasEmergency))
        return;

    data->aliasCount = 0;
    if (aliasWanted) {
        strncpy(data->aliasCall, call, sizeof(data->aliasCall) - 1);
        data->aliasCall[sizeof(data->aliasCall) - 1] = '\0';
        data->aliasCount = dmrAlias_encode(data->aliasCall, data->aliasLc);
    }

    uint8_t count = data->aliasCount;
    if (position) {
        const struct dmrGpsInfo info = { here.latitude, here.longitude };
        dmrGpsInfo_encode(&info, data->aliasLc[count]);
        count++;
    }

    data->positionOn = position;
    data->positionAt = now;
    dmr_setTxExtras(data->aliasLc, count, markCalls);
    data->extrasKnown = true;
    data->extrasEmergency = markCalls;
}
