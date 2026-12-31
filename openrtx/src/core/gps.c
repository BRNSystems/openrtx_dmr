/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "core/gps.h"
#include <minmea.h>
#include <stdio.h>
#include "core/state.h"
#include "core/gpx_log.h"
#include "core/gps_trip.h"
#include "core/gps_survey.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include <string.h>
#include <stdbool.h>
#include <math.h>

#define KNOTS2KMH(x) ((((int) x) * 1852) / 1000)
#define EARTH_RADIUS_M 6371000.0f  // Mean Earth radius
#define MICRODEG_RAD (3.14159265f / 180000000.0f)
#define RAD_DEG (180.0f / 3.14159265f)

static bool gpsEnabled = false;

#ifdef CONFIG_RTC
static bool rtcSyncDone = false;
static void syncRtc(datetime_t timestamp)
{
    if(state.settings.gpsSetTime == false) {
        rtcSyncDone = false;
        return;
    }

    if(rtcSyncDone)
        return;

    platform_setTime(timestamp);
    rtcSyncDone = true;
}
#endif

#ifdef CONFIG_FLASH_FS
static void updateSurvey(const gps_t *gps)
{
    const uint8_t opMode = rtx_getOpmode();
    const struct surveyReading reading = {
        .frequency = rtx_getRxFrequency(),
        .rssi = (int16_t) rtx_getRssi(),
        .mode = opMode,
        .open = rtx_rxSquelchOpen(),
        .receiving = (opMode != OPMODE_NONE) && (opMode != OPMODE_SCOPE)
                     && !rtx_isTransmitting(),
    };

    gpsSurvey_update(gps, &reading, state.settings.gpsSurvey);
}
#endif

void gps_task(const struct gpsDevice *dev)
{
    char sentence[2*MINMEA_MAX_LENGTH];
    int ret;

    // No GPS, return
    if(dev == NULL)
        return;

    // Handle GPS turn on/off
    if(state.settings.gps_enabled != gpsEnabled)
    {
        gpsEnabled = state.settings.gps_enabled;

        if(gpsEnabled)
            gps_enable(dev);
        else
            gps_disable(dev);
    }

    // GPS disabled, nothing to do
    if(gpsEnabled == false)
        return;

    // Acquire a new NMEA sentence from GPS
    ret = gps_getSentence(dev, sentence, sizeof(sentence));
    if(ret <= 0)
        return;

    // Parse the sentence. Work on a local state copy to minimize the time
    // spent with the state mutex locked
    gps_t gps_data;
    pthread_mutex_lock(&state_mutex);
    gps_data = state.gps_data;
    pthread_mutex_unlock(&state_mutex);

    int32_t sId = minmea_sentence_id(sentence, false);
    switch(sId)
    {
        case MINMEA_SENTENCE_RMC:
        {
            struct minmea_sentence_rmc frame;
            if (minmea_parse_rmc(&frame, sentence))
            {
                gps_data.timestamp.hour = frame.time.hours;
                gps_data.timestamp.minute = frame.time.minutes;
                gps_data.timestamp.second = frame.time.seconds;
                gps_data.timestamp.day = 0;
                gps_data.timestamp.date = frame.date.day;
                gps_data.timestamp.month = frame.date.month;
                gps_data.timestamp.year = frame.date.year;
                gps_data.speed = KNOTS2KMH(minmea_toint(&frame.speed));
                #ifdef CONFIG_RTC
                if(frame.valid)
                    syncRtc(gps_data.timestamp);
                #endif
            }
        }
        break;

        case MINMEA_SENTENCE_GGA:
        {
            struct minmea_sentence_gga frame;
            if (minmea_parse_gga(&frame, sentence))
            {
                gps_data.latitude = minmea_tofixedpoint(&frame.latitude);
                gps_data.longitude = minmea_tofixedpoint(&frame.longitude);
                gps_data.fix_quality = frame.fix_quality;
                gps_data.satellites_tracked = frame.satellites_tracked;
                gps_data.altitude = minmea_toint(&frame.altitude);
            }
        }
        break;

        case MINMEA_SENTENCE_GSA:
        {
            gps_data.active_sats = 0;
            struct minmea_sentence_gsa frame;
            if (minmea_parse_gsa(&frame, sentence))
            {
                gps_data.hdop = minmea_toscaledint(&frame.hdop, 100);
                gps_data.fix_type = frame.fix_type;
                for (int i = 0; i < 12; i++)
                {
                    if (frame.sats[i] > 0 && frame.sats[i] <= 32)
                    {
                        gps_data.active_sats |= 1U << (frame.sats[i] - 1);
                    }
                }
            }
        }
        break;

        case MINMEA_SENTENCE_GSV:
        {
            // Parse only sentences 1 - 3, maximum 12 satellites
            struct minmea_sentence_gsv frame;
            if (minmea_parse_gsv(&frame, sentence) && (frame.msg_nr >= 1)
                && (frame.msg_nr <= 3))
            {
                gps_data.satellites_in_view = frame.total_sats;
                for (int i = 0; i < 4; i++)
                {
                    int index = 4 * (frame.msg_nr - 1) + i;
                    gps_data.satellites[index].id = frame.sats[i].nr;
                    gps_data.satellites[index].elevation = frame.sats[i].elevation;
                    gps_data.satellites[index].azimuth = frame.sats[i].azimuth;
                    gps_data.satellites[index].snr = frame.sats[i].snr;
                }

                // The last sentence: no satellites behind it. Not cleared at
                // the first, or the ones in view would come and go
                const size_t end = 4 * (size_t) frame.msg_nr;
                if ((frame.msg_nr == frame.total_msgs)
                    && (end < ARRAY_SIZE(gps_data.satellites)))
                    memset(&gps_data.satellites[end], 0x00,
                           (ARRAY_SIZE(gps_data.satellites) - end)
                               * sizeof(gpssat_t));
            }
        }
        break;

        case MINMEA_SENTENCE_VTG:
        {
            struct minmea_sentence_vtg frame;
            if (minmea_parse_vtg(&frame, sentence))
            {
                gps_data.speed = minmea_toint(&frame.speed_kph);
                gps_data.tmg_mag = minmea_toint(&frame.magnetic_track_degrees);
                gps_data.tmg_true = minmea_toint(&frame.true_track_degrees);
            }
        }
        break;

        // Ignore this message as we take data from RMC
        case MINMEA_SENTENCE_GLL: break;

        // These messages are never sent by the Jumpstar JS-M710 Module
        case MINMEA_SENTENCE_GST: break;
        case MINMEA_SENTENCE_ZDA: break;

        // Error handling
        case MINMEA_INVALID: break;
        case MINMEA_UNKNOWN: break;
    }

    // Update GPS data inside radio state
    pthread_mutex_lock(&state_mutex);
    state.gps_data = gps_data;
    pthread_mutex_unlock(&state_mutex);

    #ifdef CONFIG_FLASH_FS
    gpxLog_update(&gps_data, state.settings.gpxLog);
    updateSurvey(&gps_data);
    #endif
    #ifdef CONFIG_GPS_TRIP
    gpsTrip_update(&gps_data);
    #endif
}

bool gps_hasPosition(const gps_t *gps)
{
    return (gps->fix_quality != FIX_QUALITY_NO_FIX) &&
           (gps->fix_quality != FIX_QUALITY_ESTIMATED);
}

uint32_t gps_distance(const int32_t lat1, const int32_t lon1,
                      const int32_t lat2, const int32_t lon2)
{
    const float phi1 = lat1 * MICRODEG_RAD;
    const float phi2 = lat2 * MICRODEG_RAD;
    const float halfDphi = (lat2 - lat1) * MICRODEG_RAD / 2.0f;
    const float halfDlambda = (lon2 - lon1) * MICRODEG_RAD / 2.0f;
    const float sinPhi = sinf(halfDphi);
    const float sinLambda = sinf(halfDlambda);
    const float a = (sinPhi * sinPhi) +
                    (cosf(phi1) * cosf(phi2) * sinLambda * sinLambda);
    const float c = 2.0f * atan2f(sqrtf(a), sqrtf(1.0f - a));

    return (uint32_t)(EARTH_RADIUS_M * c + 0.5f);
}

uint16_t gps_bearing(const int32_t lat1, const int32_t lon1,
                     const int32_t lat2, const int32_t lon2)
{
    const float phi1 = lat1 * MICRODEG_RAD;
    const float phi2 = lat2 * MICRODEG_RAD;
    const float dLambda = (lon2 - lon1) * MICRODEG_RAD;
    const float y = sinf(dLambda) * cosf(phi2);
    const float x = (cosf(phi1) * sinf(phi2)) -
                    (sinf(phi1) * cosf(phi2) * cosf(dLambda));
    float deg = atan2f(y, x) * RAD_DEG;

    if (deg < 0.0f)
        deg += 360.0f;

    uint16_t rounded = (uint16_t)(deg + 0.5f);
    if (rounded >= 360)
        rounded -= 360;

    return rounded;
}
