/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OOK_RX_H
#define OOK_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Decoders for keyed carriers (docs/specs/ook-rx.md): from the on and off
 * times that OokReader gives to what a device said. One file for each kind
 * of device in protocols/data/ook_rx/. Pure.
 */

#define OOK_TRAIN_MAX 512     ///< Times kept, enough for the longest frame.
#define OOK_FRAME_MAX 128     ///< Times compared of two unknown frames.
#define OOK_TRAIN_END_US 2200 ///< A pause this long may end a frame.
#define OOK_CANDIDATES 4      ///< Messages waiting for a second one.
#define OOK_REPEAT_MS 2000    ///< In which it has to come.
#define OOK_NO_HUMIDITY 0xFF  ///< ookMessage.humidity: none.

/**
 * Kinds of device. New ones at the end: their numbers go over the host link.
 */
enum ookKind {
    OOK_KIND_UNKNOWN = 0, ///< Repeats itself, but no decoder knows it.
    OOK_KIND_REMOTE,      ///< Fixed code that a preset can send.
    OOK_KIND_ROLLING,     ///< Rolling code: its kind and nothing else.
    OOK_KIND_NEXUS,       ///< Nexus and alike, temperature and humidity.
    OOK_KIND_LACROSSE,    ///< La Crosse TX3, TX4.
    OOK_KIND_OREGON,      ///< Oregon Scientific 2.1 and 3.0.
    OOK_KIND_WH2,         ///< Fine Offset WH2.
    OOK_KIND_SL109,       ///< Oregon Scientific SL-109H.
    OOK_KIND_ACURITE,     ///< AcuRite 0964TX, 00606TX, 00592TXR.
    OOK_KIND_F007TH,      ///< Ambient Weather F007TH.
    OOK_KIND_NUM,         ///< Number of kinds, not a kind.
};

/**
 * Bits of ookMessage.flags.
 */
enum ookFlag {
    OOK_HAS_TEMPERATURE = 0x01, ///< temperature is there.
    OOK_BATTERY_LOW = 0x02,     ///< The device says so.
    OOK_VERIFIED = 0x04,        ///< A strong checksum: once is enough.
};

/**
 * What a device said.
 */
struct ookMessage {
    uint32_t id;         ///< Of the device; of a remote its code.
    int16_t temperature; ///< Tenths of a degree Celsius.
    uint16_t pulse_us;   ///< Remote: as in struct ook_remote_profile.
    uint8_t kind;        ///< enum ookKind.
    uint8_t flags;       ///< enum ookFlag.
    uint8_t channel;     ///< Of a sensor, 0 for none.
    uint8_t humidity;    ///< Percent, or OOK_NO_HUMIDITY.
    uint8_t protocol;    ///< Remote: enum ook_protocol.
    uint8_t argument;    ///< Remote: as in struct ook_remote_profile.
    uint8_t extra;       ///< Remote: as in struct ook_remote_profile.
};

/**
 * Times in us, above 0 with the carrier, below 0 without, in turns. The last
 * one is a pause of OOK_TRAIN_END_US or more; a frame is looked for backwards
 * from there.
 */
struct ookTrain {
    const int16_t *times; ///< The times.
    size_t count;         ///< Number of them.
};

/**
 * Collects times and runs the decoders. Zero it before use.
 */
struct ookCollector {
    int16_t times[OOK_TRAIN_MAX];                ///< History.
    int16_t clean[OOK_TRAIN_MAX];                ///< The same, no noise.
    struct ookMessage candidate[OOK_CANDIDATES]; ///< Seen once.
    uint32_t candidateTick[OOK_CANDIDATES];      ///< When, ms.
    size_t count;                                ///< Times in the history.
    size_t cleanCount;                           ///< Times in clean.
    int16_t before[OOK_FRAME_MAX]; ///< Unknown frame before, its start.
    size_t beforeCount;            ///< Its times, all of them.
    uint8_t next;                  ///< Place of the next candidate.
    bool looked;                   ///< The frame at the end was looked at.
};

/**
 * What ookCollector_add() found.
 */
enum ookFound {
    OOK_FOUND_NONE = 0, ///< Nothing yet.
    OOK_FOUND_MESSAGE,  ///< A message, checked or heard twice.
    OOK_FOUND_FRAME,    ///< A frame no decoder takes, a second time.
};

/**
 * Add a time and look for a message if a frame may have ended with it.
 *
 * @param c: the collector.
 * @param time: us, as OokReader gives it.
 * @param tick: time now, ms.
 * @param message: filled for OOK_FOUND_MESSAGE.
 * @return enum ookFound.
 */
enum ookFound ookCollector_add(struct ookCollector *c, const int16_t time,
                               const uint32_t tick, struct ookMessage *message);

/**
 * Times of the frame that ended last.
 *
 * @param c: the collector, after it said OOK_FOUND_FRAME.
 * @return the frame, its closing pause last.
 */
struct ookTrain ookCollector_frame(const struct ookCollector *c);

/**
 * Run every decoder on a train.
 *
 * @param train: ends with a pause.
 * @param message: filled.
 * @return true for a message, which without OOK_VERIFIED needs a second one.
 */
bool ookDecode(const struct ookTrain *train, struct ookMessage *message);

/**
 * Whether two messages are of the same device: the same kind, ID and
 * channel, and the same code for a remote.
 */
bool ookMessage_sameDevice(const struct ookMessage *a,
                           const struct ookMessage *b);

/**
 * @param kind: enum ookKind.
 * @return its name for the screen, "?" for a number out of range.
 */
const char *ookKind_name(const uint8_t kind);

/**
 * Describe a message in one line: "EV1527 12345 3", "Nexus 2A1/1 21.5C 43%".
 *
 * @param message: the message.
 * @param text: filled.
 * @param size: its bytes, 40 is enough.
 */
void ookMessage_describe(const struct ookMessage *message, char *text,
                         const size_t size);

#ifdef __cplusplus
}
#endif

#endif // OOK_RX_H
