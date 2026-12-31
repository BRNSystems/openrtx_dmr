/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SAME_H
#define SAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Headers of the weather alerts of the US, Specific Area Message Encoding
 * (docs/specs/weather-alerts.md).
 */

#define SAME_START "ZCZC"
#define SAME_START_LENGTH 4U
#define SAME_AFTER_PLACES 22U ///< Characters after the plus sign.
#define SAME_HEADER_MAX 252U  ///< Longest header: 31 places.
#define SAME_SENDER_LENGTH 8U

/**
 * Which alerts are shown, settings_t.sameRx.
 */
enum sameRx {
    SAME_RX_OFF = 0,  ///< None.
    SAME_RX_WARNINGS, ///< All but tests and administrative messages.
    SAME_RX_ALL,      ///< All.
    SAME_RX_NUM,      ///< Number of choices, not a choice.
};

/**
 * Sound for an alert that is shown, settings_t.sameSound.
 */
enum sameSound {
    SAME_SOUND_OFF = 0, ///< None.
    SAME_SOUND_BEEPS,   ///< Three beeps.
    SAME_SOUND_SIREN,   ///< Two tones for ten seconds.
    SAME_SOUND_NUM,     ///< Number of choices, not a choice.
};

/**
 * What a header says.
 */
struct sameAlert {
    const char *places; ///< First place in the header, 7 characters each.
    uint16_t minutes;   ///< How long the alert holds.
    uint16_t day;       ///< Day of the year it was sent, from 1, UTC.
    uint8_t placeCount; ///< Number of places, 1 to 31.
    uint8_t hour;       ///< Time it was sent, UTC.
    uint8_t minute;     ///< Likewise.
    char event[4];      ///< Three letters.
    char sender[SAME_SENDER_LENGTH + 1U]; ///< Without the spaces after it.
};

/**
 * Read a header.
 *
 * @param header: from ZCZC on, NUL terminated; places points into it.
 * @param alert: filled with what it says.
 * @return length of the header, or -EBADMSG if it is not a valid one.
 */
int same_parse(const char *header, struct sameAlert *alert);

/**
 * @param event: three letters.
 * @return true for tests and messages that are no warning.
 */
bool same_isTest(const char *event);

/**
 * Whether an alert is for one of the places wanted.
 *
 * @param alert: the alert.
 * @param wanted: state and county (FIPS), five digits each; two digits, or
 * the county 000, are the whole state. Other characters may stand between
 * them. Without any place all alerts are wanted.
 * @return true if it is, or if it holds for the whole country.
 */
bool same_isFor(const struct sameAlert *alert, const char *wanted);

/**
 * Describe an alert: event, places, how long and since when. Places which do
 * not fit are counted.
 *
 * @param alert: the alert.
 * @param text: filled with the text.
 * @param size: size of text, at least 64.
 */
void same_describe(const struct sameAlert *alert, char *text,
                   const size_t size);

#ifdef __cplusplus
}
#endif

#endif // SAME_H
