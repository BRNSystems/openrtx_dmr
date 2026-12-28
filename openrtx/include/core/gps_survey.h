/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef GPS_SURVEY_H
#define GPS_SURVEY_H

#include "core/datatypes.h"
#include "core/gps.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Coverage survey: while the GPS has a fix and the radio stays on one
 * frequency, a line every settings_t gpsSurvey period with the position and
 * the mean signal level since the line before, in a CSV file per UTC day:
 *
 *     time,latitude,longitude,frequency,mode,rssi,open
 *     2026-12-28T10:15:30Z,48.148600,17.107700,145600000,fm,-97,1
 *
 * The frequency is in Hz, rssi in dBm, open is 1 if the squelch opened.
 * Lines are kept in RAM and written GPS_SURVEY_BATCH at a time, and when the
 * fix is lost, the survey is switched off and at shutdown.
 */

#define GPS_SURVEY_DIR "/signal" ///< Directory of the files.
#define GPS_SURVEY_BATCH 8U      ///< Lines kept in RAM before a write.
#define GPS_SURVEY_PATH_MAX 24U  ///< Bytes of a path, NUL included.

/**
 * What the receiver hears at a moment.
 */
struct surveyReading {
    freq_t frequency; ///< RX frequency, Hz.
    int16_t rssi;     ///< Signal level, dBm.
    uint8_t mode;     ///< enum opmode.
    bool open;        ///< The squelch is open.
    bool receiving;   ///< False while transmitting or sweeping.
};

/**
 * Take a reading into account and write what is due. Call from the GPS task
 * after each update of the GPS data.
 *
 * @param gps: the GPS data.
 * @param reading: what the receiver hears.
 * @param mode: settings_t gpsSurvey, enum gpsSurvey.
 */
void gpsSurvey_update(const gps_t *gps, const struct surveyReading *reading,
                      const uint8_t mode);

/**
 * Write the lines kept in RAM. They are dropped even when the write fails.
 *
 * @return 0, -ENODEV without a volume, or the error of the file system.
 */
int gpsSurvey_flush(void);

/**
 * Path of the file of a UTC day, "/signal/YYYYMMDD.csv".
 *
 * @param buf: destination, GPS_SURVEY_PATH_MAX bytes.
 * @param time: a time of that day.
 */
void gpsSurvey_path(char *buf, const datetime_t *time);

#ifdef __cplusplus
}
#endif

#endif // GPS_SURVEY_H
