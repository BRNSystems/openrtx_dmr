/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_DMR

#include "core/gps.h"
#include "core/locator.h"
#include "core/position.h"
#include "core/settings_table.h"
#include "core/utils.h"
#include "ui/ui_default.h"
#include <stdio.h>
#include <string.h>

/*
 * Settings > DMR Extras: talker alias, call alert, radio check, emergency
 * and the colour code finder (docs/specs/dmr-extras.md). The mic gain of
 * DMR is in Settings > DMR, that of FM in Settings > FM.
 */
const uint16_t ui_dmrExtrasSettings[] = {
    SETTING_DMR_REPLY,          SETTING_DMR_ADMIT,
    SETTING_DMR_TONES,          SETTING_DMR_ALIAS_TX,
    SETTING_DMR_CALL_ALERT_ACK, SETTING_DMR_RADIO_CHECK_REPLY,
    SETTING_DMR_EMERGENCY,      SETTING_DMR_CC_FINDER,
    SETTING_DMR_DATA_ACK,       SETTING_USB_NET_TX,
    SETTING_DMR_UDP_COMPRESS,   SETTING_DMR_PING_REPLY,
    SETTING_DMR_PREAMBLE,       SETTING_DMR_POSITION_TX,
    SETTING_DMR_VOICE_LEVEL,
#ifdef CONFIG_DMR_ROAM
    SETTING_DMR_ROAM,           SETTING_DMR_ROAM_WAKE,
#endif
};

const uint8_t ui_dmrExtrasSettingsNum = ARRAY_SIZE(ui_dmrExtrasSettings);

void _ui_dmrPlace(char *buf, const size_t size, const int32_t latitude,
                  const int32_t longitude)
{
    buf[0] = '\0';
#ifdef CONFIG_WAYPOINTS
    static const char *const points[] = { "N", "NE", "E", "SE",
                                          "S", "SW", "W", "NW" };
    struct position here;

    if (position_get(&here, &last_state.gps_data, &last_state.settings)
        == POSITION_NONE) {
        char locator[LOCATOR_SIZE];
        locator_print(locator, latitude, longitude);
        snprintf(buf, size, "%.6s", locator);
        return;
    }

    _ui_waypointsDistance(buf, size,
                          gps_distance(here.latitude, here.longitude, latitude,
                                       longitude));
    const uint16_t bearing = gps_bearing(here.latitude, here.longitude,
                                         latitude, longitude);
    const size_t used = strlen(buf);
    snprintf(buf + used, size - used, " %s",
             points[((bearing + 22) / 45) % ARRAY_SIZE(points)]);
#else
    (void)size;
    (void)latitude;
    (void)longitude;
#endif
}

#endif
