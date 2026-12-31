/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CORE_OOK_RX_H
#define CORE_OOK_RX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocols/data/ook.h"
#include "protocols/data/ook_rx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * What the mode OOK heard (docs/specs/ook-rx.md): a list of devices, the
 * last on and off times, and the samples themselves while the host link asks
 * for them. On the heap while the mode is on. Every function may be called
 * from any thread.
 */

#define OOK_RX_MAX 12            ///< Devices in the list.
#define OOK_RX_TIMES 512         ///< Last times kept.
#define OOK_RX_UNKNOWN_TIMES 200 ///< Times kept of the last unknown one.
#define OOK_RX_SAMPLES 8192      ///< Samples kept while they are read.
#define OOK_RX_CAPTURE_MS 2000   ///< Without a read the capture ends.
#define OOK_RX_NEW_MS 10000      ///< Silence before a device counts anew.
#define OOK_RX_TEXT_SIZE 40      ///< For ookMessage_describe().

/**
 * A device of the list.
 */
struct ookHeard {
    struct ookMessage message; ///< Last one.
    uint32_t tick;             ///< When, ms.
    uint16_t repeats;          ///< Messages since it was first heard.
};

/**
 * What the reader sees, to judge the reception.
 */
struct ookSignal {
    uint16_t noise; ///< OokReader::noiseLevel().
    int16_t level;  ///< OokReader::carrierLevel().
    bool carrier;   ///< OokReader::carrier().
};

/**
 * Where the rings of samples and times are.
 */
struct ookRxStatus {
    struct ookSignal signal; ///< Last one.
    uint32_t generation;     ///< See ookRx_generation().
    uint32_t times;          ///< Times read since the mode started.
    uint32_t samples;        ///< Samples since the capture started.
    uint8_t count;           ///< Devices in the list.
    bool capture;            ///< Samples are kept.
};

/**
 * Allocate the list, empty.
 *
 * @return 0 or -ENOMEM.
 */
int ookRx_open(void);

/**
 * Free the list.
 */
void ookRx_close(void);

/**
 * Forget the devices heard.
 *
 * @return 0, -EPERM if the list is not open.
 */
int ookRx_clear(void);

/**
 * Add a message to the list, in place of the last one of the same device.
 * Fixed codes within OOK_RX_NEW_MS of a rolling code are left out: they may
 * be a piece of it.
 *
 * @param message: the message.
 * @param tick: time now, ms.
 * @return true if the device was not heard for OOK_RX_NEW_MS.
 */
bool ookRx_add(const struct ookMessage *message, const uint32_t tick);

/**
 * Add a frame no decoder knows. Its times are kept to be looked at, there is
 * no way to send them. Nothing is kept near a rolling code: it may be a
 * damaged frame of it.
 *
 * @param frame: the frame.
 * @param tick: time now, ms.
 * @return as ookRx_add().
 */
bool ookRx_addUnknown(const struct ookTrain *frame, const uint32_t tick);

/**
 * Keep the times and the signal of a block.
 *
 * @param times: the times.
 * @param count: number of them.
 * @param signal: the signal.
 */
void ookRx_pushTimes(const int16_t *times, const size_t count,
                     const struct ookSignal *signal);

/**
 * Keep samples, if there is a capture.
 *
 * @param samples: the samples.
 * @param count: number of them, OOK_RX_SAMPLES at most.
 * @param tick: time now, ms.
 */
void ookRx_pushSamples(const int16_t *samples, const size_t count,
                       const uint32_t tick);

/**
 * Get a device.
 *
 * @param index: 0 the last heard.
 * @param heard: filled.
 * @return 0, -EPERM if the list is not open, -ENOENT past the last.
 */
int ookRx_get(const size_t index, struct ookHeard *heard);

/**
 * Get times of the last unknown frame.
 *
 * @param first: number of the first one.
 * @param times: filled.
 * @param max: room in times.
 * @return number of times, 0 past the end, -EPERM.
 */
int ookRx_unknown(const size_t first, int16_t *times, const size_t max);

/**
 * @param status: filled.
 * @return 0 or -EPERM.
 */
int ookRx_status(struct ookRxStatus *status);

/**
 * Counts messages added, 0 while the list is not open.
 */
uint32_t ookRx_generation(void);

/**
 * Start or stop to keep samples.
 *
 * @param on: start, from position 0.
 * @param tick: time now, ms.
 * @return 0, -EPERM or -ENOMEM.
 */
int ookRx_capture(const bool on, const uint32_t tick);

/**
 * Read from the last samples or times.
 *
 * @param samples: true for the samples, false for the times.
 * @param position: first one wanted, counted from the start. Set to the one
 * given: a later one if it is lost already.
 * @param out: filled.
 * @param max: room in out.
 * @param tick: time now, ms.
 * @return number given, 0 if there is none yet, -EPERM, -ENOENT without a
 * capture.
 */
int ookRx_read(const bool samples, uint32_t *position, int16_t *out,
               const size_t max, const uint32_t tick);

/**
 * Make a preset of a message that is a fixed code.
 *
 * @param message: the message.
 * @param remote: filled, without a name.
 * @return true if it can be sent; false for all but OOK_KIND_REMOTE.
 */
bool ookRx_toRemote(const struct ookMessage *message,
                    struct ook_remote_profile *remote);

#ifdef __cplusplus
}
#endif

#endif // CORE_OOK_RX_H
