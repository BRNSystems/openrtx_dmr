/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RX_ALL_H
#define RX_ALL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Reception of every digital mode on one channel, docs/specs/all-modes.md: the
 * radio searches in OPMODE_DETECT, receives in the mode found and searches
 * again. Whatever transmits does it in the mode of the channel. Pure logic:
 * the caller tunes, keeps the clock and reads the receiver.
 */

/**
 * Times, in ms.
 */
enum rxAllTime {
    RX_ALL_DEAF_MS = 2000,    ///< A signal without a call: search again.
    RX_ALL_FM_AGAIN_MS = 300, ///< Until FM, when it was FM before.
};

/**
 * How long the mode of a signal is kept after it, setting all_hold.
 */
enum rxAllHold {
    RX_ALL_HOLD_1S = 0,
    RX_ALL_HOLD_3S,
    RX_ALL_HOLD_5S,
    RX_ALL_HOLD_10S,
    RX_ALL_HOLDS, ///< Number of choices, not a choice.
};

/**
 * A signal without a digital mode is heard in FM after this, setting all_fm.
 */
enum rxAllFm {
    RX_ALL_FM_OFF = 0, ///< It is not.
    RX_ALL_FM_500MS,
    RX_ALL_FM_1S,
    RX_ALL_FM_2S,
    RX_ALL_FMS, ///< Number of choices, not a choice.
};

/**
 * What the receiver does.
 */
struct rxAllInput {
    bool used;     ///< The radio transmits, or is about to.
    bool carrier;  ///< The signal is above the squelch.
    bool heard;    ///< The mode tuned hears its signal.
    uint8_t found; ///< Mode found while searching, OPMODE_NONE: none.
    uint8_t hold;  ///< enum rxAllHold.
    uint8_t fm;    ///< enum rxAllFm.
};

/**
 * State. Fields are private to core/rx_all.c.
 */
struct rxAll {
    uint32_t heardAt;   ///< The mode tuned heard its signal, or was tuned.
    uint32_t quietAt;   ///< Searching: the last moment without a signal.
    uint32_t fmAt;      ///< The last time FM was heard.
    uint32_t deafSince; ///< A signal, but nothing heard.
    uint8_t home;       ///< Mode of the channel.
    uint8_t mode;       ///< Mode to tune.
    uint8_t deaf;       ///< Mode that heard nothing in this signal.
    bool wasFm;         ///< fmAt is valid.
    bool wasHeard;      ///< The mode tuned heard something.
    bool wasUsed;       ///< The radio sent something, nothing heard since.
    bool isSure;        ///< It was found twice in this signal.
};

/**
 * Whether a channel of this mode may receive all of them.
 *
 * @param mode: enum opmode.
 * @return true for voice modes.
 */
bool rxAll_isFor(const uint8_t mode);

/**
 * Begin to search.
 *
 * @param all: state.
 * @param home: mode of the channel, enum opmode.
 * @param now: time in ms.
 */
void rxAll_start(struct rxAll *all, const uint8_t home, const uint32_t now);

/**
 * Follow the receiver. To be called again and again.
 *
 * @param all: state.
 * @param in: what the receiver does.
 * @param now: time in ms.
 * @return the mode to tune, enum opmode: OPMODE_DETECT to search.
 */
uint8_t rxAll_update(struct rxAll *all, const struct rxAllInput *in,
                     const uint32_t now);

#ifdef __cplusplus
}
#endif

#endif // RX_ALL_H
