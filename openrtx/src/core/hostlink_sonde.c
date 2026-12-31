/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/hostlink_sonde.h"

#include <errno.h>
#include <string.h>

#include "core/gps.h"
#include "core/sonde_rx.h"
#include "core/state.h"
#include "core/utils.h"
#include "interfaces/delays.h"

#define NO_DISTANCE 0xFFFFFFFFU ///< Without one of the two positions.
#define NO_BEARING 0xFFFFU

#define FLAG_POSITION 0x01U
#define FLAG_ENCRYPTED 0x02U
#define FLAG_IN_FLIGHT 0x04U
#define FLAG_FALLING 0x08U
#define MAKE_SHIFT 4U ///< Bits 4 and 5: enum sondeMake.

static uint8_t flagsOf(const struct sondeData *data)
{
    uint8_t flags = data->make << MAKE_SHIFT;

    if (data->hasPosition)
        flags |= FLAG_POSITION;
    if (data->encrypted)
        flags |= FLAG_ENCRYPTED;
    if (data->inFlight)
        flags |= FLAG_IN_FLIGHT;
    if (data->falling)
        flags |= FLAG_FALLING;

    return flags;
}

/*
 * Distance and direction from the own position, 6 bytes.
 */
static void putWay(uint8_t *p, const struct sondeData *data)
{
    uint32_t distance = NO_DISTANCE;
    uint16_t bearing = NO_BEARING;

#ifdef CONFIG_GPS
    const gps_t *gps = &state.gps_data;
    if (data->hasPosition && gps_hasPosition(gps)) {
        distance = gps_distance(gps->latitude, gps->longitude, data->latitude,
                                data->longitude);
        bearing = gps_bearing(gps->latitude, gps->longitude, data->latitude,
                              data->longitude);
    }
#else
    (void)data;
#endif

    putLe32(p, distance);
    putLe16(p + 4, bearing);
}

int hostlink_sondeCommand(const uint8_t *arg, const size_t len, uint8_t *resp,
                          size_t *respLen)
{
    struct sondeHeard heard;

    if (len != 1U)
        return -EINVAL;

    const int ret = sondeRx_get(arg[0], &heard);
    if (ret < 0)
        return ret;

    const struct sondeData *data = &heard.data;
    putLe32(resp, (uint32_t)getTick() - heard.tick);
    memcpy(resp + 4, data->serial, SONDE_SERIAL_LENGTH);
    putLe16(resp + 12, data->number);
    resp[14] = flagsOf(data);
    resp[15] = data->satellites;
    resp[16] = data->battery;
    putLe32(resp + 17, (uint32_t)data->latitude);
    putLe32(resp + 21, (uint32_t)data->longitude);
    putLe32(resp + 25, (uint32_t)data->altitude);
    putLe16(resp + 29, (uint16_t)data->climb);
    putLe16(resp + 31, data->speed);
    putLe16(resp + 33, data->heading);
    putWay(resp + 35, data);
    *respLen = HOSTLINK_SONDE_BYTES;
    return 0;
}
