/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OOK_DECODERS_H
#define OOK_DECODERS_H

#include "protocols/data/ook_rx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The decoders of protocols/data/ook_rx/, for ookDecode() and the tests, and
 * what they share.
 */

#define OOK_HALVES_MAX 512 ///< Half bits of a Manchester frame, at most.

/// PT2262, EV1527 and the other rc-switch codes.
bool ookRemote_decode(const struct ookTrain *train, struct ookMessage *m);
/// Self-learning Intertechno, 32 bits.
bool ookIntertechno_decode(const struct ookTrain *train, struct ookMessage *m);
/// The plain Manchester codes OOK mode sends.
bool ookManchester_decode(const struct ookTrain *train, struct ookMessage *m);
/// KeeLoq: only that it is one.
bool ookKeeloq_decode(const struct ookTrain *train, struct ookMessage *m);
/// Nexus and alike.
bool ookNexus_decode(const struct ookTrain *train, struct ookMessage *m);
/// La Crosse TX3, TX4.
bool ookLacrosse_decode(const struct ookTrain *train, struct ookMessage *m);
/// Oregon Scientific 2.1 and 3.0.
bool ookOregon_decode(const struct ookTrain *train, struct ookMessage *m);
/// Fine Offset WH2.
bool ookWh2_decode(const struct ookTrain *train, struct ookMessage *m);
/// Oregon Scientific SL-109H.
bool ookSl109_decode(const struct ookTrain *train, struct ookMessage *m);
/// AcuRite 0964TX, 00606TX and 00592TXR.
bool ookAcurite_decode(const struct ookTrain *train, struct ookMessage *m);
/// Ambient Weather F007TH.
bool ookF007th_decode(const struct ookTrain *train, struct ookMessage *m);

/**
 * How the bits of a frame are told apart by one of two lengths, us.
 */
struct ookLengths {
    uint16_t zero;  ///< Length of a bit 0.
    uint16_t one;   ///< Length of a bit 1.
    uint16_t other; ///< Length of what is between the bits.
};

/**
 * Whether a time is about as long as expected: 30 % and 90 us either way,
 * what the reader of the times may add or take.
 *
 * @param time: us, either sign.
 * @param expected: us.
 */
bool ookTime_near(const int16_t time, const uint32_t expected);

/**
 * Read a frame whose bits are in the lengths of the marks. The pause after
 * the last mark is the end of the train.
 *
 * @param train: the train.
 * @param l: the lengths.
 * @param bits: number of bits.
 * @param data: filled, first bit in the top bit of the first byte.
 * @return true if every length fits.
 */
bool ookTrain_markBits(const struct ookTrain *train, const struct ookLengths *l,
                       const size_t bits, uint8_t *data);

/**
 * Read a frame whose bits are in the pauses between short marks; a last
 * mark closes it.
 *
 * @param train: the train.
 * @param l: the lengths.
 * @param end: shortest pause between two frames, us.
 * @param bits: number of bits.
 * @param data: filled, first bit in the top bit of the first byte.
 * @return true if every length fits.
 */
bool ookTrain_pauseBits(const struct ookTrain *train,
                        const struct ookLengths *l, const uint16_t end,
                        const size_t bits, uint8_t *data);

/**
 * Half bits of the frame at the end of a train that is Manchester coded at
 * 1024 bits a second, the rate of the Oregon Scientific and F007TH sensors.
 *
 * @param train: the train.
 * @param halves: filled, OOK_HALVES_MAX / 8 bytes, 1 with the carrier.
 * @return number of half bits, 0 if a length does not fit.
 */
size_t ookTrain_halves(const struct ookTrain *train, uint8_t *halves);

/**
 * Read a bit field, first bit first.
 *
 * @param data: bytes, the first bit in the top bit of the first.
 * @param first: number of the first bit.
 * @param count: bits, 32 at most.
 */
uint32_t ookBits_get(const uint8_t *data, const size_t first,
                     const size_t count);

/**
 * Read a 12 bit two's complement temperature, tenths of a degree.
 */
int16_t ookBits_temperature(const uint8_t *data, const size_t first);

/**
 * Fill a message of a sensor.
 *
 * @return false if the values make no sense, for a wrong frame that passed.
 */
bool ookMessage_sensor(struct ookMessage *m, const uint8_t kind,
                       const uint32_t id, const uint8_t channel,
                       const int16_t temperature, const uint8_t humidity);

/**
 * Sequence hash of the AcuRite 00606TX and the F007TH sensors.
 *
 * @param data: the bytes hashed.
 * @param count: number of them.
 * @param key: of the first bit.
 * @param hash: start value.
 * @return the hash.
 */
uint8_t ookBits_hash(const uint8_t *data, const size_t count, uint8_t key,
                     uint8_t hash);

#ifdef __cplusplus
}
#endif

#endif // OOK_DECODERS_H
