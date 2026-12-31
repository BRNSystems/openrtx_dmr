/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PARROT_H
#define PARROT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Parrot repeater, docs/specs/parrot.md: an over received is recorded and
 * sent once when the channel is free again (setting parrot).
 */

#define PARROT_MEMORY 8 ///< Overs whose lengths are kept.

/**
 * An over of the last time, for the loop protection.
 */
struct parrotOver {
    uint32_t at;     ///< Its end, tick in ms.
    uint32_t ms;     ///< Its length; 0: unused.
    uint32_t source; ///< Hash of the station, 0 where the mode has none.
};

/**
 * The overs heard and sent lately.
 */
struct parrotMemory {
    struct parrotOver over[PARROT_MEMORY];
    uint8_t next; ///< Written next.
};

/**
 * Whether an over may be the repetition of another one, by another parrot:
 * as long as one kept, and not known to be of the same station.
 *
 * @param mem: the overs kept.
 * @param over: the over, not yet in mem.
 * @return true if it must not be repeated.
 */
bool parrot_isEcho(const struct parrotMemory *mem,
                   const struct parrotOver *over);

/**
 * Keep an over.
 *
 * @param mem: the overs kept, all zero at first.
 * @param over: heard, or sent by this radio.
 */
void parrot_remember(struct parrotMemory *mem, const struct parrotOver *over);

/**
 * Turn a parrot set to end with the power off. Called once at boot, with the
 * settings loaded, before the threads run.
 */
void parrot_init(void);

/**
 * Do the work, every few ms: host link thread.
 *
 * @param now: tick, ms.
 */
void parrot_run(const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // PARROT_H
