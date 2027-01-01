/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SAT_TRACK_H
#define SAT_TRACK_H

#include "core/sat_pass.h"
#include "core/settings.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A satellite followed: where it is, and while it is over the horizon the
 * Doppler shift of the channel in use corrected, if the setting sat_doppler
 * says so. It never transmits.
 * All of it belongs to the UI thread.
 */

#define SAT_DOPPLER_STEP_HZ 500 ///< Smallest change of the frequencies.

/**
 * Change of the frequencies while an SSTV picture is received, setting
 * sat_picture: each one leaves a gap in it.
 */
enum satPicture {
    SAT_PICTURE_500 = 0, ///< As otherwise.
    SAT_PICTURE_1K,
    SAT_PICTURE_2K,
    SAT_PICTURE_HOLD, ///< None before its end.
    SAT_PICTURE_NUM,  ///< Number of choices, not a choice.
};

/**
 * Smallest change of the frequencies during a picture.
 *
 * @param picture: enum satPicture.
 * @return Hz.
 */
int32_t satTrack_pictureStep(const uint8_t picture);

/**
 * What is followed.
 */
struct satTrackStatus {
    struct satLook look; ///< Where it is.
    uint32_t end;        ///< When it sets.
    char name[TLE_NAME_SIZE];
};

/**
 * Follow a satellite, instead of any other.
 *
 * @param tle: its elements.
 * @param observer: the place.
 * @param end: when the pass ends: then it is no longer followed.
 * @return 0, -ENOMEM, or the error of sgp4_init().
 */
int satTrack_start(const struct tle *tle, const struct satObserver *observer,
                   const uint32_t end);

/**
 * Follow no satellite. Its frequencies are used as they are after the next
 * configuration of the radio.
 */
void satTrack_stop(void);

/**
 * @return true while a satellite is followed.
 */
bool satTrack_running(void);

/**
 * @param status: filled with what is followed.
 * @return false when nothing is.
 */
bool satTrack_getStatus(struct satTrackStatus *status);

/**
 * Work out where the satellite is, once a second. To be left out during a
 * transmission, whose frequency must not move.
 *
 * @param now: the time, as in core/sat_pass.h.
 * @param observer: the place, NULL for the last one known.
 * @param frequency: the higher one of the channel, Hz.
 * @param mode: enum satDoppler.
 * @param step: smallest change, Hz: SAT_DOPPLER_STEP_HZ, or during a picture
 * that of satTrack_pictureStep().
 * @return true if the radio has to be configured again.
 */
bool satTrack_update(const uint32_t now, const struct satObserver *observer,
                     const uint32_t frequency, const uint8_t mode,
                     const int32_t step);

/**
 * Correct the frequencies of the channel in use.
 *
 * @param rx: receive frequency, Hz, changed in place.
 * @param tx: transmit frequency, left alone if the corrected one is outside
 * the bands of the radio.
 */
void satTrack_correct(uint32_t *rx, uint32_t *tx);

#ifdef __cplusplus
}
#endif

#endif // SAT_TRACK_H
