/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/sat_track.h"
#include "core/scope.h"
#include "interfaces/platform.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

/**
 * What is followed, on the heap meanwhile.
 */
struct track {
    struct satellite sat;
    struct satObserver observer;
    struct satTrackStatus status;
    uint32_t time; ///< Of the last update.
    float rate;    ///< Corrected for now, km/s, 0 for not at all.
    uint8_t mode;  ///< enum satDoppler.
};

static struct track *track;

int satTrack_start(const struct tle *tle, const struct satObserver *observer,
                   const uint32_t end)
{
    struct track *next = calloc(1, sizeof(*next));

    if (next == NULL)
        return -ENOMEM;

    const int ret = satPass_prepare(&next->sat, tle);
    if (ret < 0) {
        free(next);
        return ret;
    }

    memcpy(next->status.name, tle->name, sizeof(next->status.name));
    next->observer = *observer;
    next->status.end = end;
    free(track);
    track = next;
    return 0;
}

void satTrack_stop(void)
{
    free(track);
    track = NULL;
}

bool satTrack_running(void)
{
    return track != NULL;
}

bool satTrack_getStatus(struct satTrackStatus *status)
{
    if (track == NULL)
        return false;

    *status = track->status;
    return true;
}

int32_t satTrack_pictureStep(const uint8_t picture)
{
    static const int32_t steps[SAT_PICTURE_NUM] = { SAT_DOPPLER_STEP_HZ, 1000,
                                                    2000, INT32_MAX };

    return steps[picture % SAT_PICTURE_NUM];
}

bool satTrack_update(const uint32_t now, const struct satObserver *observer,
                     const uint32_t frequency, const uint8_t mode,
                     const int32_t step)
{
    if ((track == NULL) || (now == track->time))
        return false;

    track->time = now;
    if (observer != NULL)
        track->observer = *observer;
    if ((now > track->status.end)
        || (satPass_look(&track->sat, &track->observer, now,
                         &track->status.look)
            < 0)) {
        satTrack_stop();
        return true;
    }

    // Below the horizon there is nothing to hear: the frequency stays
    const struct satLook *look = &track->status.look;
    const bool wanted = (mode != SAT_DOPPLER_OFF) && (look->elevation >= 0.0f);
    const float rate = wanted ? look->rate : 0.0f;
    const int32_t change = satPass_doppler(frequency, rate - track->rate);
    if ((mode == track->mode) && (abs(change) < step))
        return false;

    track->mode = mode;
    track->rate = rate;
    return true;
}

void satTrack_correct(uint32_t *rx, uint32_t *tx)
{
    if ((track == NULL) || (track->mode == SAT_DOPPLER_OFF))
        return;

    const hwInfo_t *hw = platform_getHwInfo();
    const uint32_t shiftedTx = *tx - satPass_doppler(*tx, track->rate);

    *rx += satPass_doppler(*rx, track->rate);
    if ((track->mode == SAT_DOPPLER_BOTH) && scope_inBand(shiftedTx, hw))
        *tx = shiftedTx;
}
