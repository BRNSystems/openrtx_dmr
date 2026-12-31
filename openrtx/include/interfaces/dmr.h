/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_H
#define DMR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR link layer interface, for radios whose baseband chip implements the
 * DMR air interface (4FSK modem, TDMA timing, framing and FEC). The vocoder
 * is not part of it: voice crosses this interface as AMBE+2 frames. Packet
 * data crosses it as the payloads of data bursts, framed above it
 * (protocols/data/dmr_data.h).
 *
 * All functions are called from the rtx thread.
 */

#define DMR_VOICE_FRAME_BYTES 9 ///< One AMBE+2 frame, 20 ms of speech.
#define DMR_ALL_CALL 0xFFFFFF   ///< Destination ID of an all call.
#define DMR_RX_GROUP_SIZE 32    ///< Maximum talkgroups in an RX group.
#define DMR_DATA_BLOCK_BYTES 12 ///< Payload of a data burst, before FEC.
#define DMR_DATA_BLOCK_MAX 24   ///< ... of the largest one, rate 1.
#define DMR_LC_ALIAS_BYTES 9    ///< An embedded link control: FLCO to data.
#define DMR_LC_ALIAS_MAX \
    5                           ///< Embedded LCs of one talker alias, and
                                ///  of the position.

/**
 * Data types of the data bursts carried by this interface, ETSI TS 102 361-1
 * 9.3.6.
 */
enum dmrDataType {
    DMR_DATA_TERMINATOR = 2, ///< Terminator with link control.
    DMR_DATA_CSBK = 3,       ///< Control signalling block.
    DMR_DATA_HEADER = 6,     ///< Data header.
    DMR_DATA_RATE12 = 7,     ///< Rate 1/2 data block, 12 bytes.
    DMR_DATA_RATE34 = 8,     ///< Rate 3/4 data block, 18 bytes.
    DMR_DATA_RATE1 = 10,     ///< Rate 1 data block, 24 bytes, no FEC.
};

/**
 * Payload of a data burst, ETSI TS 102 361-1 7.2 and B.2.
 *
 * @param type: enum dmrDataType.
 * @return payload length, in bytes.
 */
static inline size_t dmr_blockBytes(const uint8_t type)
{
    switch (type) {
        case DMR_DATA_RATE34:
            return 18;
        case DMR_DATA_RATE1:
            return DMR_DATA_BLOCK_MAX;
        default:
            return DMR_DATA_BLOCK_BYTES;
    }
}

/**
 * A received data burst.
 */
struct dmrDataBlock {
    uint8_t data[DMR_DATA_BLOCK_MAX]; ///< Payload, FEC removed.
    uint8_t type;                     ///< enum dmrDataType.
    bool crcOk;                       ///< The chip found its CRC valid.
};

/**
 * Bursts of a data transmission: preamble CSBKs if any, a data header, then data blocks of one
 * rate, then a terminator if there is one.
 */
struct dmrDataBursts {
    const uint8_t *bytes;    ///< Payloads, one right after the other.
    const uint8_t *preamble; ///< Those of the CSBKs before them.
    uint8_t preambles;       ///< Number of CSBKs, 0 for none.
    uint8_t blocks;          ///< Data blocks, 0 for a header alone.
    uint8_t rate;            ///< enum dmrDataType of the data blocks.
    bool terminator;         ///< A terminator's link control ends the bytes.
};

/**
 * Feature set IDs (FID) of the link control, ETSI TS 102 361-2 7.2.1: the
 * standard one, and the manufacturer IDs whose voice calls carry AMBE+2.
 */
enum dmrFid {
    DMR_FID_ETSI = 0x00, ///< Standard feature set.
    DMR_FID_DMRA = 0x10, ///< Motorola.
};

/**
 * Which received group calls are played.
 */
enum dmrTgFilter {
    DMR_TG_FILTER_NONE = 0, ///< All calls on the timeslot and colour code.
    DMR_TG_FILTER_RXG = 1,  ///< Channel talkgroup and its RX group list.
    DMR_TG_FILTER_TG = 2,   ///< Channel talkgroup only.
};

/**
 * Parameters of a DMR channel.
 */
struct dmrConfig {
    uint32_t ownId; ///< Own DMR ID, 24 bit.
    uint32_t dstId; ///< Talkgroup or private call ID, 24 bit.
    uint32_t rxGroup[DMR_RX_GROUP_SIZE]; ///< RX group list talkgroups.
    uint8_t rxGroupSize;                 ///< Number of entries in rxGroup.
    uint8_t fid;                         ///< Voice LC feature set ID.
    uint8_t colorCode : 4,               ///< Colour code, 0 - 15.
        timeslot      : 2,               ///< Timeslot, 1 or 2.
        privateCall   : 1,               ///< Destination is a private call.
        repeater      : 1;               ///< Repeater (RMO), not simplex.
    uint8_t tgFilter  : 2,               ///< Call filter, enum dmrTgFilter.
        ccAny         : 1,               ///< Receive on any colour code.
        micGain       : 4,               ///< Mic gain, 3 dB steps, 0: -12 dB.
        anySlot       : 1;               ///< Receive in either timeslot.
};

/**
 * State the RF stage must be in, as requested by the link layer. The power
 * amplifier itself is keyed per burst by the link layer.
 */
enum dmrRadioState {
    DMR_RADIO_RX = 0, ///< Receive on the RX frequency.
    DMR_RADIO_TX = 1, ///< Transmit on the TX frequency, PA gated per burst.
};

/**
 * Information about the call being received.
 */
struct dmrCallInfo {
    uint32_t srcId;    ///< Source DMR ID.
    uint32_t dstId;    ///< Destination talkgroup or ID.
    uint32_t callSeq;  ///< Incremented at the start of every received call.
    uint8_t colorCode; ///< Colour code being received.
    uint8_t fid;       ///< Feature set ID of the call's link control.
    uint8_t seenColorCode; ///< Colour code of the last signal heard.
    bool seenValid;    ///< seenColorCode was heard since the start.
    bool emergency;    ///< The call's service options carry the emergency bit.
    bool privateCall;  ///< Call is a private call.
    bool active;       ///< A voice call is being received.
    bool synced;       ///< Locked on a DMR signal, maybe no voice.
};

/**
 * Switch the baseband chip to DMR and start the link layer.
 *
 * @return 0 on success, a negative errno value otherwise.
 */
int dmr_enable(void);

/**
 * Stop the link layer and release the baseband chip.
 */
void dmr_disable(void);

/**
 * Apply new channel parameters. Takes effect at the next call.
 *
 * @param cfg: new parameters.
 */
void dmr_configure(const struct dmrConfig *cfg);

/**
 * Request the start of a voice transmission. In repeater mode the repeater
 * is woken up first.
 */
void dmr_startTx(void);

/**
 * Request the end of the current voice transmission. The link layer sends
 * the terminator and then returns to receive.
 */
void dmr_stopTx(void);

/**
 * @return true while a transmission, terminator included, is in progress.
 */
bool dmr_txActive(void);

/**
 * @return true if the repeater did not answer the wake-up requests.
 */
bool dmr_txFailed(void);

/**
 * @return the state the RF stage must be in.
 */
enum dmrRadioState dmr_radioState(void);

/**
 * Tell the link layer whether the RF stage is in transmit, so that it may key
 * the power amplifier.
 *
 * @param armed: true when the RF stage is transmitting on the TX frequency.
 */
void dmr_armPa(const bool armed);

/**
 * Get the next received voice frame.
 *
 * @param frame: destination, DMR_VOICE_FRAME_BYTES long.
 * @return 0 on success, -EAGAIN if no frame is available.
 */
int dmr_popRxFrame(uint8_t *frame);

/**
 * Queue a voice frame for transmission.
 *
 * @param frame: source, DMR_VOICE_FRAME_BYTES long.
 * @return 0 on success, -EAGAIN if the queue is full.
 */
int dmr_pushTxFrame(const uint8_t *frame);

/**
 * Transmit a data packet, in consecutive bursts of the channel timeslot. In repeater mode the repeater
 * is woken up first. dmr_txActive() is true until the last burst is sent.
 *
 * @param bursts: the bursts. The payloads are not copied, they must stay
 * valid until dmr_txActive() returns false.
 * @return 0 on success, -EBUSY if a transmission is in progress.
 */
int dmr_sendData(const struct dmrDataBursts *bursts);

/**
 * Get the next received data burst, of any packet on the channel's timeslot
 * and colour code.
 *
 * @param block: destination.
 * @return 0 on success, -EAGAIN if no burst is available.
 */
int dmr_popRxData(struct dmrDataBlock *block);

/**
 * Transmit one control signalling block in the channel's timeslot, as a
 * data transmission: in repeater mode the repeater is woken up first.
 * dmr_txActive() is true until it is sent.
 *
 * @param csbk: the 12 octets of the block, CRC included (the layout is that
 * of protocols/data/dmr_signal.h); copied.
 * @return 0 on success, -EBUSY if a transmission is in progress.
 */
int dmr_sendCsbk(const uint8_t *csbk);

/**
 * Send one wake-up burst to the repeater of the channel, and nothing after
 * it. dmr_txActive() is true until the repeater was heard; without an answer
 * dmr_txFailed() becomes true and dmr_stopTx() ends the attempt.
 *
 * @return 0 on success, -EBUSY if a transmission is in progress or the
 * channel is no repeater.
 */
int dmr_wake(void);

/**
 * Set the talker alias carried in the embedded signalling of the next voice
 * transmissions, and whether they carry the emergency service option. With
 * neither the embedded signalling is the call's own link control, as
 * always.
 *
 * @param lc: the alias LCs, header first, DMR_LC_ALIAS_BYTES each; copied.
 * @param count: number of LCs, 0 for no alias, at most DMR_LC_ALIAS_MAX.
 * @param emergency: set the emergency bit in the service options of the
 * call's link control.
 */
void dmr_setTxExtras(const uint8_t (*lc)[DMR_LC_ALIAS_BYTES],
                     const size_t count, const bool emergency);

/**
 * Get the next talker alias LC heard, of any call on the channel's timeslot
 * and colour code.
 *
 * @param lc: destination, DMR_LC_ALIAS_BYTES long.
 * @return 0 on success, -EAGAIN if none is waiting.
 */
int dmr_popRxAlias(uint8_t *lc);

/**
 * Get information about the call being received.
 *
 * @param info: destination.
 */
void dmr_getCallInfo(struct dmrCallInfo *info);

#ifdef __cplusplus
}
#endif

#endif // DMR_H
