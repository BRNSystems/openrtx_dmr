/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/rx_filter.h"

#include <new>

#include "core/RxFilter.hpp"
#include "core/state.h"
#include "hwconfig.h"

struct rxFilter {
    RxFilter impl; ///< The filter.
};

#ifdef CONFIG_RX_FILTER

bool rxFilter_wanted(const settings_t *s)
{
    return (s->rxBass != 0) || (s->rxMid != 0) || (s->rxTreble != 0)
        || (s->rxNotch != RX_NOTCH_OFF);
}

struct rxFilter *rxFilter_create(const pathId path, const bool discriminator)
{
    if (!rxFilter_wanted(&state.settings)
        || (audioPath_getInfo(path).prio != PRIO_RX))
        return NULL;

    struct rxFilter *filter = new (std::nothrow) rxFilter;
    if ((filter != NULL) && discriminator)
        filter->impl.takeDiscriminator();

    return filter;
}

void rxFilter_process(struct rxFilter *filter, int16_t *samples,
                      const size_t count)
{
    if (filter == NULL)
        return;

    const settings_t *s = &state.settings;
    struct rxFilterConfig cfg;
    cfg.notchHz = s->rxNotchHz;
    cfg.bass = s->rxBass;
    cfg.mid = s->rxMid;
    cfg.treble = s->rxTreble;
    cfg.notch = s->rxNotch;

    filter->impl.configure(cfg);
    filter->impl.process(samples, count);
}

void rxFilter_destroy(struct rxFilter *filter)
{
    delete filter;
}

#else

// Without the filters their code stays out of images that are nearly full

bool rxFilter_wanted(const settings_t *)
{
    return false;
}

struct rxFilter *rxFilter_create(const pathId, const bool)
{
    return NULL;
}

void rxFilter_process(struct rxFilter *, int16_t *, const size_t)
{
}

void rxFilter_destroy(struct rxFilter *)
{
}

#endif
