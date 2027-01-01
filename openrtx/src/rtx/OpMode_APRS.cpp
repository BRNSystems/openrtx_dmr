/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#ifdef CONFIG_APRS

#include "rtx/OpMode_APRS.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

#include "core/auto_tx.h"
#include "core/game_link.h"
#include "core/hostlink_kiss.h"
#include "core/gps.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "protocols/data/aprs.h"
#include "protocols/data/fx25.h"
#include "protocols/data/il2p.h"

#ifdef CONFIG_PACKET_FAST
#ifndef CONFIG_POCSAG_TX_AMPLITUDE
#define CONFIG_POCSAG_TX_AMPLITUDE 12000
#endif

#ifndef CONFIG_POCSAG_TX_INVERTED
#define CONFIG_POCSAG_TX_INVERTED 0
#endif

#ifndef CONFIG_POCSAG_TX_COMP_GAIN
#define CONFIG_POCSAG_TX_COMP_GAIN 0
#endif

#ifndef CONFIG_POCSAG_TX_COMP_TAU_US
#define CONFIG_POCSAG_TX_COMP_TAU_US 0
#endif

static constexpr uint16_t FAST_BAUD = Il2pReceiver::BAUD;
static constexpr size_t FAST_PREAMBLE = 150U;    ///< Bytes, 250 ms.
static constexpr uint8_t FAST_EDGE_SAMPLES = 6U; ///< Of the 10 of a bit.
/// The POCSAG one gives 4400 Hz of deviation, this 2400 Hz.
static constexpr int16_t FAST_AMPLITUDE = CONFIG_POCSAG_TX_AMPLITUDE * 6 / 11;
#endif

OpMode_APRS::OpMode_APRS()
    : frameBits(0U)
    , txStream(-1)
    , txPath(-1)
    , flushBlocks(0U)
    , txRunning(false)
    , messengerTx(false)
    , gameTx(false)
    , replyTx(false)
    , repeatTx(false)
    , messageHeld(false)
    , messageNumber(0U)
    , encoderFinished(false)
    , waitPttRelease(true)
{
#ifdef CONFIG_DATA_RX
    rxStream = -1;
    rxPath = -1;
    aprsDigi_init(&digi);
#endif
}

OpMode_APRS::~OpMode_APRS()
{
    disable();
}

void OpMode_APRS::enable()
{
    txRunning = false;
    messengerTx = false;
    messageHeld = false;
    gameTx = false;
    encoderFinished = false;
    flushBlocks = 0U;
    waitPttRelease = !platform_getPttStatus();
#ifdef CONFIG_APRS_AUTO
    aprsAuto_enter(&automatic, (uint32_t)getTick());
#endif
#ifdef CONFIG_DATA_RX
    newDecoder();
#endif
}

void OpMode_APRS::disable()
{
    stopTx();
    // Its text may be gone by the time the mode comes back
    msgDelivery_stop(&delivery);
#ifdef CONFIG_DATA_RX
    stopRx();
    dropDecoder();
#endif
    radio_disableRtx();
    rtx_ledOff(RED);
}

/*
 * The own callsign, with the SSID set, or else the one typed as "N0CALL-7".
 */
static void ownAddress(struct ax25_address *address)
{
    *address = {};
    size_t callLength = 0U;
    while ((callLength < sizeof(address->callsign) - 1U)
           && (state.settings.callsign[callLength] != '\0')
           && (state.settings.callsign[callLength] != '-')) {
        char character = state.settings.callsign[callLength];
        if ((character >= 'a') && (character <= 'z'))
            character = (char)(character - 'a' + 'A');
        address->callsign[callLength] = character;
        callLength++;
    }
    address->callsign[callLength] = '\0';

    const char *ssid = strchr(state.settings.callsign, '-');
    if (state.settings.aprsSsid != 0U)
        address->ssid = (state.settings.aprsSsid - 1U) & AX25_SSID_MASK;
    else if (ssid != nullptr)
        address->ssid = (uint8_t)(atoi(ssid + 1) & AX25_SSID_MASK);
}

/*
 * Callsign and SSID as text.
 */
static void formatCall(const struct ax25_address *address, char *call,
                       const size_t size)
{
    if (address->ssid != 0U)
        sniprintf(call, size, "%s-%u", address->callsign,
                  address->ssid & AX25_SSID_MASK);
    else
        sniprintf(call, size, "%s", address->callsign);
}

/*
 * A message frame, with its number when it is followed.
 */
static bool encodeMessage(const struct ax25_address *source, const char *to,
                          const char *text, const uint16_t number,
                          uint8_t *output, const size_t capacity, size_t *bits)
{
    static const struct ax25_address destination = { "APRS", 0U, false };
    char information[12U + APRS_MESSAGE_MAX_LENGTH + APRS_MESSAGE_NUMBER_SIZE];

    if (!aprs_format_message(to, text, information, sizeof(information)))
        return false;
    if ((number != 0U)
        && !aprs_add_message_number(information, sizeof(information), number))
        return false;

    return ax25_encode_ui(&destination, source, nullptr, 0U,
                          (const uint8_t *)information, strlen(information),
                          output, capacity, bits);
}

bool OpMode_APRS::startTx(const bool message)
{
    if (!message)
        return startPosition();

    struct ax25_address source;
    ownAddress(&source);

    // Messages come from the messenger, the settings keep their defaults
    const char *to = state.settings.aprs_message_to;
    const char *text = state.settings.aprs_message_text;
#ifdef CONFIG_APRS
    to = state.messengerDestinationCall;
    text = state.messengerText;
#endif

    frame = std::make_unique<uint8_t[]>(AX25_FRAME_CAPACITY);
    memset(frame.get(), 0x7e, TX_PREAMBLE_FLAGS);
    const uint16_t number = (delivery.tag != 0) ? messageNumber : 0U;
    if (!encodeMessage(&source, to, text, number,
                       frame.get() + TX_PREAMBLE_FLAGS,
                       AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS, &frameBits)) {
        frame.reset();
        return false;
    }

    frameBits += TX_PREAMBLE_FLAGS * 8U;
    return transmitFrame();
}

bool OpMode_APRS::startInformation(const struct ax25_path *path,
                                   const char *information, const size_t length)
{
    static const struct ax25_address destination = { "APRS", 0U, false };
    struct ax25_address source;

    ownAddress(&source);
    frame = std::make_unique<uint8_t[]>(AX25_FRAME_CAPACITY);
    memset(frame.get(), 0x7e, TX_PREAMBLE_FLAGS);
    if (!ax25_encode_ui(&destination, &source, path->address, path->length,
                        (const uint8_t *)information, length,
                        frame.get() + TX_PREAMBLE_FLAGS,
                        AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS, &frameBits)) {
        frame.reset();
        return false;
    }

    frameBits += TX_PREAMBLE_FLAGS * 8U;
    return transmitFrame();
}

bool OpMode_APRS::startPosition()
{
    struct aprsBeaconPlan plan;
    struct aprsBeaconText text;
    struct aprsFix fix;
    const struct ax25_path direct = {};
    char information[APRS_BEACON_INFO_SIZE];
    aprsBeacon_settings(&state.settings, &plan, &text);
    aprsBeacon_fix(&state.gps_data, &state.settings, &fix);
    if (!fix.valid)
        return false;

    const size_t length = aprsBeacon_format(&text, &fix, information);
    if ((length == 0U) || !startInformation(&direct, information, length))
        return false;

#ifdef CONFIG_APRS_AUTO
    aprsBeacon_sent(&automatic.beacon, &fix, APRS_REASON_PTT,
                    (uint32_t)getTick());
#endif
    return true;
}

/**
 * Replace the frame by the same one in an FX.25 block. One too long for it is
 * sent as it is.
 */
void OpMode_APRS::wrapFx25()
{
    auto wrapped = std::make_unique<uint8_t[]>(AX25_FRAME_CAPACITY);
    memset(wrapped.get(), 0x7e, TX_PREAMBLE_FLAGS);

    const int length = fx25_encode(frame.get() + TX_PREAMBLE_FLAGS,
                                   frameBits - (TX_PREAMBLE_FLAGS * 8U),
                                   wrapped.get() + TX_PREAMBLE_FLAGS,
                                   AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS);
    if (length < 0)
        return;

    frame = std::move(wrapped);
    frameBits = (TX_PREAMBLE_FLAGS + (size_t)length) * 8U;
}

/**
 * Replace the frame by the same one in an IL2P packet.
 */
void OpMode_APRS::wrapIl2p()
{
    static_assert(TX_PREAMBLE_FLAGS + IL2P_PACKET_MAX + 1U
                      <= AX25_FRAME_CAPACITY,
                  "The longest IL2P packet and a byte after it");
    constexpr size_t BODY_CAPACITY = AX25_MAX_BODY + AX25_FCS_BYTES;

    auto body = std::make_unique<uint8_t[]>(BODY_CAPACITY);
    const size_t bodyLength = ax25_unpack(
        frame.get() + TX_PREAMBLE_FLAGS,
        AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS,
        frameBits - (TX_PREAMBLE_FLAGS * 8U), body.get(), BODY_CAPACITY);
    if (bodyLength == 0U)
        return;

    // Alternating bits before the packet and for a byte after it
    auto wrapped = std::make_unique<uint8_t[]>(AX25_FRAME_CAPACITY);
    memset(wrapped.get(), 0xaa, AX25_FRAME_CAPACITY);
    const int length = il2p_encode(body.get(), bodyLength,
                                   wrapped.get() + TX_PREAMBLE_FLAGS,
                                   IL2P_PACKET_MAX);
    if (length < 0)
        return;

    const size_t total = TX_PREAMBLE_FLAGS + (size_t)length + 1U;
    il2p_toNrzi(wrapped.get(), total);
    frame = std::move(wrapped);
    frameBits = total * 8U;
}

#ifdef CONFIG_PACKET_FAST
bool OpMode_APRS::startFast()
{
    constexpr size_t CAPACITY = FAST_PREAMBLE + IL2P_PACKET_MAX + 1U;
    constexpr size_t BODY_CAPACITY = AX25_MAX_BODY + AX25_FCS_BYTES;

    auto body = std::make_unique<uint8_t[]>(BODY_CAPACITY);
    const size_t bodyLength = ax25_unpack(
        frame.get() + TX_PREAMBLE_FLAGS,
        AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS,
        frameBits - (TX_PREAMBLE_FLAGS * 8U), body.get(), BODY_CAPACITY);

    // Alternating bits before the packet and for a byte after it
    frame = std::make_unique<uint8_t[]>(CAPACITY);
    memset(frame.get(), 0xaa, CAPACITY);
    const int length = il2p_encode(body.get(), bodyLength,
                                   frame.get() + FAST_PREAMBLE,
                                   IL2P_PACKET_MAX);
    if (length < 0)
        return false;

    // A 1 is the higher frequency, in the POCSAG modulator the lower one
    fastModulator.reset(new (std::nothrow) struct pocsag_modulator);
    if (!fastModulator
        || !pocsag_modulator_init(fastModulator.get(), frame.get(),
                                  FAST_PREAMBLE + (size_t)length + 1U,
                                  TX_SAMPLE_RATE, FAST_BAUD, FAST_AMPLITUDE,
                                  !CONFIG_POCSAG_TX_INVERTED))
        return false;

    pocsag_modulator_setSlope(fastModulator.get(), FAST_EDGE_SAMPLES);
    pocsag_modulator_set_compensation(fastModulator.get(),
                                      CONFIG_POCSAG_TX_COMP_GAIN,
                                      CONFIG_POCSAG_TX_COMP_TAU_US);
    return true;
}
#endif

bool OpMode_APRS::startModulator()
{
#ifdef CONFIG_PACKET_FAST
    fastModulator.reset();
    if (state.settings.aprs4800)
        return startFast();
#endif
    addErrorCorrection();

    return ax25_modulator_init(&modulator, frame.get(), AX25_FRAME_CAPACITY,
                               frameBits, TX_SAMPLE_RATE, 10000U);
}

size_t OpMode_APRS::modulate(stream_sample_t *output)
{
#ifdef CONFIG_PACKET_FAST
    if (fastModulator)
        return pocsag_modulator_generate(fastModulator.get(), output,
                                         TX_BLOCK_SAMPLES);
#endif
    return ax25_modulator_generate(&modulator, output, TX_BLOCK_SAMPLES);
}

void OpMode_APRS::addErrorCorrection()
{
    switch (state.settings.aprsFec) {
        case APRS_FEC_FX25:
            wrapFx25();
            break;
        case APRS_FEC_IL2P:
            wrapIl2p();
            break;
        default:
            break;
    }
}

bool OpMode_APRS::transmitFrame()
{
#ifdef CONFIG_DATA_RX
    stopRx();
#endif
    if (!startModulator()) {
        frame.reset();
        return false;
    }

    sampleBuffer = std::make_unique<stream_sample_t[]>(TX_BUFFER_SAMPLES);
    memset(sampleBuffer.get(), 0, TX_BUFFER_SAMPLES * sizeof(stream_sample_t));
    txPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if (txPath < 0) {
        sampleBuffer.reset();
        frame.reset();
        return false;
    }

    radio_enableTx();
    txStream = audioStream_start(txPath, sampleBuffer.get(), TX_BUFFER_SAMPLES,
                                 TX_SAMPLE_RATE,
                                 STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (txStream < 0) {
        radio_disableRtx();
        audioPath_release(txPath);
        txPath = -1;
        sampleBuffer.reset();
        frame.reset();
        return false;
    }

    txRunning = true;
    encoderFinished = false;
    flushBlocks = 0U;
    return true;
}

void OpMode_APRS::updateTx(rtxStatus_t *const status)
{
    stream_sample_t *idleBuffer = outputStream_getIdleBuffer(txStream);
    if (idleBuffer == nullptr) {
        finishTx(status);
        status->opStatus = OFF;
        return;
    }

    if (encoderFinished) {
        memset(idleBuffer, 0, TX_BLOCK_SAMPLES * sizeof(stream_sample_t));
        if (!outputStream_sync(txStream, true)) {
            finishTx(status);
            status->opStatus = OFF;
            return;
        }
        if (++flushBlocks >= 2U) {
            finishTx(status);
            status->opStatus = OFF;
        }
        return;
    }

    const size_t generated = modulate(idleBuffer);
    if (generated < TX_BLOCK_SAMPLES) {
        memset(idleBuffer + generated, 0,
               (TX_BLOCK_SAMPLES - generated) * sizeof(stream_sample_t));
        encoderFinished = true;
        flushBlocks = 0U;
    }

    if (!outputStream_sync(txStream, true)) {
        finishTx(status);
        status->opStatus = OFF;
    }
}

/**
 * Send the frame the PC gave to the KISS bridge, if the setting, the mode
 * and txDisable still allow it; else the frame is dropped.
 */
void OpMode_APRS::sendKissFrame(rtxStatus_t *const status)
{
    constexpr size_t INFORMATION_CAPACITY = HOSTLINK_KISS_INFO_MAX;
    struct ax25_address destination;
    struct ax25_address source;
    struct ax25_path path;
    size_t informationLength;

    // On the heap: the rtx thread's stack is small
    auto information = std::make_unique<uint8_t[]>(INFORMATION_CAPACITY);
    if (!hostlink_kissTakeTx(&destination, &source, &path, information.get(),
                             INFORMATION_CAPACITY, &informationLength))
        return;

    if (!hostlink_kissTxAllowed(state.settings.kissTx != 0, true,
                                rtx_ownTxDisabled(status, false)))
        return;

    frame = std::make_unique<uint8_t[]>(AX25_FRAME_CAPACITY);
    memset(frame.get(), 0x7e, TX_PREAMBLE_FLAGS);
    if (!ax25_encode_ui(&destination, &source, path.address, path.length,
                        information.get(), informationLength,
                        frame.get() + TX_PREAMBLE_FLAGS,
                        AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS, &frameBits)) {
        frame.reset();
        return;
    }

    frameBits += TX_PREAMBLE_FLAGS * 8U;
    if (transmitFrame())
        status->opStatus = TX;
}

/**
 * Send the packet of a game waiting. The caller checked txDisable.
 */
void OpMode_APRS::sendGameFrame(rtxStatus_t *const status)
{
    constexpr size_t INFORMATION_CAPACITY = 32U;
    static_assert(INFORMATION_CAPACITY >= GAME_PACKET_MAX + 3U,
                  "A packet and its prefix");
    struct ax25_address destination;
    struct ax25_address source;
    uint8_t information[INFORMATION_CAPACITY];

    const size_t length = gameLink_takeAx25(&destination, information,
                                            sizeof(information));
    if (length == 0U)
        return;

    ownAddress(&source);
    frame = std::make_unique<uint8_t[]>(AX25_FRAME_CAPACITY);
    memset(frame.get(), 0x7e, TX_PREAMBLE_FLAGS);
    if (!ax25_encode_ui(&destination, &source, nullptr, 0U, information, length,
                        frame.get() + TX_PREAMBLE_FLAGS,
                        AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS, &frameBits)) {
        frame.reset();
        return;
    }

    frameBits += TX_PREAMBLE_FLAGS * 8U;
    if (transmitFrame()) {
        gameTx = true;
        status->opStatus = TX;
    }
}

#ifdef CONFIG_APRS_AUTO
void OpMode_APRS::sendAutomatic(rtxStatus_t *const status)
{
    const settings_t &s = state.settings;
    const bool blocked = rtx_ownTxDisabled(status, false);
    const uint32_t now = (uint32_t)getTick();
    struct aprsAutoWant want = {};
    aprsBeacon_settings(&s, &want.plan, &want.text);
    aprsBeacon_fix(&state.gps_data, &s, &want.fix);
    const bool mayAgain = autoTx_left(now);
    if (blocked || !mayAgain)
        want.plan = {};
    want.ack = (s.aprsAck != 0) && mayAgain
            && !rtx_replyDisabled(status, false);
    want.sos = state.aprsSos && !blocked;
    want.away = (status->aprsAway != 0);
    const enum aprsAutoTask task = aprsAuto_next(&automatic, &want,
                                                 rtx_channelQuiet(), now);
    if (task == APRS_AUTO_NONE)
        return;

    struct ax25_path path;
    char information[APRS_AUTO_INFO_SIZE];
    const size_t length = aprsAuto_format(&automatic, task, &want, information);
    aprsAuto_sent(&automatic, task, &want, now);
    aprsAuto_path(s.aprsPath, &path);
    if (startInformation(&path, information, length)) {
        replyTx = (task == APRS_AUTO_ACK);
        beaconTx = (task == APRS_AUTO_BEACON);
        if (task != APRS_AUTO_SOS)
            autoTx_count(now);
        status->opStatus = TX;
    }
}

void OpMode_APRS::beaconStatus(struct aprsBeaconStatus *status) const
{
    struct aprsBeaconPlan plan;
    struct aprsBeaconText text;
    struct aprsFix fix;

    aprsBeacon_settings(&state.settings, &plan, &text);
    aprsBeacon_fix(&state.gps_data, &state.settings, &fix);
    aprsBeacon_status(&automatic.beacon, &plan, &fix, (uint32_t)getTick(),
                      status);
    if ((status->hold != APRS_HOLD_OFF) && (state.settings.callsign[0] == '\0'))
        status->hold = APRS_HOLD_CALLSIGN;
}
#endif

/*
 * A new number for a message. The first after power-on depends on the
 * clock: a station that keeps the numbers heard would drop an old one.
 */
void OpMode_APRS::nextNumber()
{
    if (messageNumber == 0U) {
        const uint32_t seconds = (state.time.minute * 60U) + state.time.second;
        messageNumber = (uint16_t)(seconds % APRS_MESSAGE_NUMBER_MAX);
    }

    messageNumber = (messageNumber % APRS_MESSAGE_NUMBER_MAX) + 1U;
}

void OpMode_APRS::finishTx(rtxStatus_t *const status)
{
    beaconTx = false;
    if (messengerTx || repeatTx)
        msgDelivery_sent(&delivery, getTick());
    // With repeats to come the mode stays, to hear the acknowledgement
    if (messengerTx) {
        messageHeld = delivery.waiting && (delivery.repeats != 0U);
        if (!messageHeld)
            status->smsTxGeneration++;
        messengerTx = false;
    }
    stopTx();
}

void OpMode_APRS::deliveryDone(rtxStatus_t *const status, const uint8_t result)
{
    status->smsDeliveryTag = delivery.tag;
    status->smsDelivery = result;
    if (messageHeld)
        status->smsTxGeneration++;
    messageHeld = false;
}

void OpMode_APRS::followMessage(rtxStatus_t *const status)
{
    if (msgDelivery_poll(&delivery, getTick()) == MSG_DELIVERY_OVER)
        deliveryDone(status, SMS_DELIVERY_NO_ANSWER);
    // The messages screen blocks the PTT, not the message
    if (!delivery.due || rtx_txDisabledForFileSend(status, true)
        || !rtx_channelQuiet())
        return;

    if (startTx(true)) {
        repeatTx = true;
        status->opStatus = TX;
    } else {
        msgDelivery_sent(&delivery, getTick());
    }
}

bool OpMode_APRS::txBlocked(const rtxStatus_t *const status) const
{
    if (pttTx)
        return rtx_txDisabled(status);
    if (replyTx)
        return rtx_replyDisabled(status, false);

    return rtx_ownTxDisabled(status, gameTx || repeatTx);
}

void OpMode_APRS::stopTx()
{
#ifdef CONFIG_APRS_AUTO
    if (beaconTx)
        aprsBeacon_cut(&automatic.beacon);
    beaconTx = false;
#endif
    if (txStream >= 0) {
        audioStream_terminate(txStream);
        txStream = -1;
    }
    if (txPath >= 0) {
        audioPath_release(txPath);
        txPath = -1;
    }
    if (txRunning)
        radio_disableRtx();

    sampleBuffer.reset();
#ifdef CONFIG_PACKET_FAST
    fastModulator.reset();
#endif
    frame.reset();
    frameBits = 0U;
    txRunning = false;
    messengerTx = false;
    gameTx = false;
    replyTx = false;
    repeatTx = false;
    pttTx = false;
}

#ifdef CONFIG_DATA_RX
/*
 * Memory of the decoder for the speed set, held for the whole mode session.
 * Without it the mode only transmits.
 */
void OpMode_APRS::newDecoder()
{
    dropDecoder();
#ifdef CONFIG_PACKET_FAST
    rxFast = state.settings.aprs4800;
    if (rxFast) {
        fastReceiver.reset(new (std::nothrow) Il2pReceiver);
        return;
    }
#endif
    decoder.reset(new (std::nothrow) struct ax25_afsk_decoder);
}

void OpMode_APRS::dropDecoder()
{
    decoder.reset();
#ifdef CONFIG_PACKET_FAST
    fastReceiver.reset();
#endif
}

bool OpMode_APRS::startDecoder()
{
#ifdef CONFIG_PACKET_FAST
    if (rxFast)
        return fastReceiver != nullptr;
#endif
    return decoder && ax25_afsk_decoder_init(decoder.get(), 24000U);
}

bool OpMode_APRS::decode(const dataBlock_t &block,
                         struct ax25_address *destination,
                         struct ax25_address *source, struct ax25_path *path,
                         uint8_t *information, const size_t capacity,
                         size_t *length)
{
#ifdef CONFIG_PACKET_FAST
    if (rxFast)
        return fastReceiver->update(block.data, block.len)
            && ax25_parse_ui(fastReceiver->data(), fastReceiver->length(),
                             destination, source, path, information, capacity,
                             length);
#endif
    return ax25_afsk_decoder_process(decoder.get(), block.data, block.len,
                                     destination, source, path, information,
                                     capacity, length);
}

bool OpMode_APRS::startRx()
{
    if (rxStream >= 0)
        return true;

    constexpr size_t RX_BLOCK_SAMPLES = 480U;
    rxPath = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_RX);
    if (rxPath < 0)
        return false;

    rxBuffer = std::make_unique<stream_sample_t[]>(2U * RX_BLOCK_SAMPLES);
    memset(rxBuffer.get(), 0, 2U * RX_BLOCK_SAMPLES * sizeof(stream_sample_t));
    if (!startDecoder()) {
        audioPath_release(rxPath);
        rxPath = -1;
        rxBuffer.reset();
        return false;
    }

    rxStream = audioStream_start(rxPath, rxBuffer.get(), 2U * RX_BLOCK_SAMPLES,
                                 24000U, STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (rxStream < 0) {
        audioPath_release(rxPath);
        rxPath = -1;
        rxBuffer.reset();
        return false;
    }
    return true;
}

static bool callsign_matches(const char *left, const char *right)
{
    for (size_t i = 0U; i < 10U; i++) {
        char leftChar = left[i];
        char rightChar = right[i];
        if ((leftChar >= 'a') && (leftChar <= 'z'))
            leftChar = (char)(leftChar - 'a' + 'A');
        if ((rightChar >= 'a') && (rightChar <= 'z'))
            rightChar = (char)(rightChar - 'a' + 'A');
        if (leftChar != rightChar)
            return false;
        if (leftChar == '\0')
            return true;
    }
    return true;
}

/*
 * Whether a message is for this station, with its SSID. Not inlined, as
 * mayDigipeat().
 */
static bool __attribute__((noinline)) isOwnCall(const char *addressee)
{
    struct ax25_address own;
    char call[10];

    ownAddress(&own);
    formatCall(&own, call, sizeof(call));
    return callsign_matches(addressee, call);
}

/*
 * Whether packets of others are repeated now. Not inlined: updateRx() is on
 * the deepest path of the rtx thread's stack.
 */
static bool __attribute__((noinline)) mayDigipeat(const rtxStatus_t *status)
{
    return !rtx_ownTxDisabled(status, false) && !status->pttLocked
        && (state.settings.aprsDigi != APRS_DIGI_OFF)
        && autoTx_left((uint32_t)getTick());
}

void OpMode_APRS::updateRx(rtxStatus_t *const status)
{
#ifdef CONFIG_PACKET_FAST
    if (rxFast != (state.settings.aprs4800 != 0)) {
        stopRx();
        newDecoder();
    }
#endif
    if ((rxStream < 0) && !startRx())
        return;

    const dataBlock_t block = inputStream_getData(rxStream);
    if ((block.data == nullptr) || (block.len == 0U))
        return;

    struct ax25_address destination = {};
    struct ax25_address source = {};
    struct ax25_path path = {};
    uint8_t information[APRS_POSITION_MAX_LENGTH + 1U];
    size_t informationLength = 0U;
    if (!decode(block, &destination, &source, &path, information,
                sizeof(information), &informationLength))
        return;

    hostlink_kissRx(&destination, &source, &path, information,
                    informationLength);
    gameLink_rxAx25(&destination, &source, information, informationLength);
    reportStation(status, &destination, &source, information,
                  informationLength);
    receiveMessage(status, &source, information, informationLength);
    if (mayDigipeat(status))
        digipeat(status, &destination, &source, &path, information,
                 informationLength);
}

/**
 * Comment of a Mic-E report: its message, the speed and course when moving,
 * then its telemetry or its status text.
 */
static void miceComment(char *output, const size_t capacity,
                        const struct aprs_mice *report)
{
    int used;
    if (report->speed > 0U)
        used = sniprintf(output, capacity, "%s %ukn %u ",
                         aprs_mice_message_name(report), report->speed,
                         report->course);
    else
        used = sniprintf(output, capacity, "%s ",
                         aprs_mice_message_name(report));

    if ((used < 0) || ((size_t)used >= capacity))
        return;

    char *rest = output + used;
    const size_t left = capacity - (size_t)used;
    if (report->telemetry.channels != 0U)
        aprs_format_telemetry(&report->telemetry, rest, left);
    else
        aprs_format_comment(report->comment, report->comment_length, rest,
                            left);
}

void OpMode_APRS::reportStation(rtxStatus_t *const status,
                                const struct ax25_address *destination,
                                const struct ax25_address *source,
                                const uint8_t *information, const size_t length)
{
    struct aprs_station *heard = &status->aprsHeard;
    memset(heard, 0, sizeof(*heard));
    if (source->ssid != 0U)
        sniprintf(heard->callsign, sizeof(heard->callsign), "%s-%u",
                  source->callsign, source->ssid & AX25_SSID_MASK);
    else
        sniprintf(heard->callsign, sizeof(heard->callsign), "%s",
                  source->callsign);

    const uint8_t *text = nullptr;
    size_t textLength = 0U;
    struct aprs_mice mice;
    if (aprs_decode_mice(destination->callsign, information, length, &mice)
        == 0) {
        heard->latitude = mice.latitude;
        heard->longitude = mice.longitude;
        heard->hasPosition = true;
        miceComment(heard->comment, sizeof(heard->comment), &mice);
        status->aprsHeardGeneration++;
        return;
    }

    if (aprs_decode_position(information, length, &heard->latitude,
                             &heard->longitude, &text, &textLength)
        == 0)
        heard->hasPosition = true;
    else if (aprs_decode_status(information, length, &text, &textLength) != 0)
        textLength = 0U;

    aprs_format_comment(text, textLength, heard->comment,
                        sizeof(heard->comment));
    status->aprsHeardGeneration++;
}

void OpMode_APRS::digipeat(rtxStatus_t *const status,
                           const struct ax25_address *destination,
                           const struct ax25_address *source,
                           struct ax25_path *path, const uint8_t *information,
                           const size_t length)
{
    struct ax25_address own;
    ownAddress(&own);
    const uint32_t now = (uint32_t)getTick();
    const enum aprsDigi mode = (enum aprsDigi)state.settings.aprsDigi;
    if (!aprsDigi_process(&digi, mode, &own, destination, source, path,
                          information, length, now))
        return;

    frame = std::make_unique<uint8_t[]>(AX25_FRAME_CAPACITY);
    memset(frame.get(), 0x7e, TX_PREAMBLE_FLAGS);
    if (!ax25_encode_ui(destination, source, path->address, path->length,
                        information, length, frame.get() + TX_PREAMBLE_FLAGS,
                        AX25_FRAME_CAPACITY - TX_PREAMBLE_FLAGS, &frameBits)) {
        frame.reset();
        return;
    }

    frameBits += TX_PREAMBLE_FLAGS * 8U;
    if (transmitFrame()) {
        autoTx_count(now);
        status->opStatus = TX;
    }
}

bool OpMode_APRS::receiveAck(rtxStatus_t *const status,
                             const struct ax25_address *source,
                             const char *text)
{
    uint32_t number;
    bool rejected;
    char from[10];

    if (!aprs_decode_ack(text, &number, &rejected))
        return false;

    formatCall(source, from, sizeof(from));
    if ((number == messageNumber)
        && callsign_matches(from, state.messengerDestinationCall)
        && msgDelivery_confirm(&delivery))
        deliveryDone(status, rejected ? SMS_DELIVERY_NO_ANSWER :
                                        SMS_DELIVERY_CONFIRMED);

    return true;
}

void OpMode_APRS::receiveMessage(rtxStatus_t *const status,
                                 const struct ax25_address *source,
                                 const uint8_t *information,
                                 const size_t length)
{
    char addressee[10];
    char text[APRS_MESSAGE_MAX_LENGTH + 1U];
    size_t textLength = 0U;
    if (!aprs_decode_message(information, length, addressee, sizeof(addressee),
                             text, sizeof(text), &textLength))
        return;

    const bool forUs = isOwnCall(addressee);
    if (!forUs && !callsign_matches(addressee, "ALL"))
        return;

    if (forUs && receiveAck(status, source, text))
        return;

#ifdef CONFIG_APRS_AUTO
    // Its sender repeats a message until the acknowledgement arrives
    if (forUs) {
        char from[APRS_AUTO_CALL_SIZE];
        formatCall(source, from, sizeof(from));
        if (aprsAuto_message(&automatic, from, information, length,
                             (uint32_t)getTick()))
            return;
    }
#endif

    strncpy(status->smsRxSourceCall, source->callsign,
            sizeof(status->smsRxSourceCall) - 1U);
    if (source->ssid != 0U) {
        const size_t used = strlen(status->smsRxSourceCall);
        if (used + 2U < sizeof(status->smsRxSourceCall))
            sniprintf(status->smsRxSourceCall + used,
                      sizeof(status->smsRxSourceCall) - used, "-%u",
                      source->ssid);
    }
    strncpy(status->smsRxDestinationCall, addressee,
            sizeof(status->smsRxDestinationCall) - 1U);
    status->smsRxText[0] = '\0';
    memcpy(status->smsRxText, text, textLength);
    status->smsRxText[textLength] = '\0';
    status->smsRxTransport = SMS_TRANSPORT_APRS;
    status->smsRxGeneration++;
}

void OpMode_APRS::stopRx()
{
    if (rxStream >= 0) {
        audioStream_terminate(rxStream);
        rxStream = -1;
    }
    if (rxPath >= 0) {
        audioPath_release(rxPath);
        rxPath = -1;
    }
    rxBuffer.reset();
}
#endif

void OpMode_APRS::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
    if (status->opStatus == OFF) {
        radio_enableRx();
        status->opStatus = RX;
    }

    const bool sendRequested = status->smsTxRequest == SMS_TX_REQUEST_APRS;
    if (sendRequested) {
        status->smsTxRequest = SMS_TX_REQUEST_NONE;
        messageHeld = false;
        nextNumber();
        msgDelivery_start(&delivery, status->smsTxTag,
                          state.settings.msgRepeat);
    }

    const bool ptt = platform_getPttStatus() && !status->pttLocked;
    if (!ptt)
        waitPttRelease = true;

    const bool blocked = sendRequested ? rtx_ownTxDisabled(status, false) :
                                         rtx_txDisabled(status);
    if (!txRunning && (sendRequested || (ptt && waitPttRelease)) && !blocked) {
        if (!sendRequested)
            waitPttRelease = false;
        if (startTx(sendRequested)) {
            messengerTx = sendRequested;
            pttTx = !sendRequested;
            status->opStatus = TX;
        } else if (sendRequested) {
            status->smsTxGeneration++;
        }
    } else if (!txRunning && sendRequested) {
        status->smsTxGeneration++;
    }

    // Nothing but the message asked for where the radio tuned to by itself
    const bool own = !ptt && !status->pttLocked;
    if (!txRunning && own)
        followMessage(status);

    if (!txRunning && own && hostlink_kissTxPending())
        sendKissFrame(status);

    // The screen of the game blocks the PTT, not the game
    if (!txRunning && own && !rtx_txDisabledForFileSend(status, true))
        sendGameFrame(status);

#ifdef CONFIG_APRS_AUTO
    if (!txRunning && (own || (status->aprsAway != 0)))
        sendAutomatic(status);
#endif

    // TX disabled during a transmission, e.g. by a menu: stop now
    if (txRunning && txBlocked(status)) {
        if (beaconTx)
            stopTx();
        finishTx(status);
        status->opStatus = OFF;
    }

    if (txRunning) {
        rtx_ledOn(RED);
        updateTx(status);
    } else {
        rtx_ledOff(RED);
#ifdef CONFIG_DATA_RX
        if (!ptt && (status->aprsAway == 0))
            updateRx(status);
#endif
        sleepFor(0u, 5u);
    }
}

#endif