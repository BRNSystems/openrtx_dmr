/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/rssi.h"

#define UHF_START_HZ 300000000U ///< VHF below, UHF from here.
#define S9_DBM (-73)            ///< As rssiToSlevel() in core/utils.c.
#define S0_DBM (-127)           ///< S9 less nine S-units of 6 dB.
#define SUNIT_DB 6              ///< dB per S-unit up to S9.
#define MAX_OVER_S9 60          ///< Largest "S9+N" shown.
#define S9_93_SHIFT 20          ///< From S9 at -93 dBm to S9 at -73 dBm.

bool rssi_sqlValid(const int16_t dbm)
{
    return (dbm >= RSSI_SQL_MIN) && (dbm <= RSSI_SQL_MAX);
}

bool rssi_offsetValid(const int16_t offset)
{
    return (offset >= -RSSI_OFFSET_MAX) && (offset <= RSSI_OFFSET_MAX);
}

int8_t rssi_sqlFromLevel(const uint8_t level)
{
    const int16_t span = RSSI_SQL_MAX - RSSI_SQL_MIN;
    const int16_t lvl = (level > RSSI_SQL_LEVELS) ? RSSI_SQL_LEVELS : level;

    return (int8_t)(RSSI_SQL_MIN + (lvl * span) / RSSI_SQL_LEVELS);
}

uint8_t rssi_sqlToLevel(const int8_t dbm)
{
    const int16_t span = RSSI_SQL_MAX - RSSI_SQL_MIN;
    int16_t above = dbm - RSSI_SQL_MIN;

    if (above < 0)
        above = 0;
    if (above > span)
        above = span;

    return (uint8_t)((above * RSSI_SQL_LEVELS + (span / 2)) / span);
}

int8_t rssi_sqlStep(const int8_t dbm, const int8_t delta)
{
    int16_t next = (int16_t)dbm + delta;

    if (next < RSSI_SQL_MIN)
        next = RSSI_SQL_MIN;
    if (next > RSSI_SQL_MAX)
        next = RSSI_SQL_MAX;

    return (int8_t)next;
}

bool rssi_sqlUpdate(const bool open, const rssi_t rssi, const rssi_t sql,
                    const uint8_t hysteresis)
{
    if (!open && (rssi > (sql + hysteresis)))
        return true;
    if (open && (rssi < (sql - hysteresis)))
        return false;

    return open;
}

int8_t rssi_bandOffset(const freq_t freq, const int8_t vhf, const int8_t uhf)
{
    return (freq < UHF_START_HZ) ? vhf : uhf;
}

void rssi_sUnitName(const rssi_t dbm, char *buf)
{
    buf[0] = 'S';

    if (dbm <= S9_DBM) {
        rssi_t unit = (dbm - S0_DBM) / SUNIT_DB;
        if (unit < 0)
            unit = 0;

        buf[1] = (char)('0' + unit);
        buf[2] = '\0';
        return;
    }

    rssi_t over = dbm - S9_DBM;
    if (over > MAX_OVER_S9)
        over = MAX_OVER_S9;

    char *p = buf + 1;
    *p++ = '9';
    *p++ = '+';
    if (over >= 10)
        *p++ = (char)('0' + (over / 10));
    *p++ = (char)('0' + (over % 10));
    *p = '\0';
}

rssi_t rssi_sMeterLevel(const rssi_t dbm, const uint8_t scale)
{
    return (scale == SMETER_S9_93) ? (dbm + S9_93_SHIFT) : dbm;
}

void rssi_checkSettings(int8_t *sqlDbm, const uint8_t sqlLevel,
                        int8_t *offsetVhf, int8_t *offsetUhf)
{
    if (!rssi_sqlValid(*sqlDbm))
        *sqlDbm = rssi_sqlFromLevel(sqlLevel);
    if (!rssi_offsetValid(*offsetVhf))
        *offsetVhf = 0;
    if (!rssi_offsetValid(*offsetUhf))
        *offsetUhf = 0;
}
