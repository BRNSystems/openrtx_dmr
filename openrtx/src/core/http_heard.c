/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/aprs_stations.h"
#include "core/gps.h"
#include "core/http_rows.h"
#include "core/ook_rx.h"
#include "core/pocsag_rx.h"
#include "core/position.h"
#include "core/sonde_rx.h"
#include "core/state.h"
#include "protocols/data/sms_history.h"

#define TENTHS 10
#define KM_TENTH 100        ///< Metres of a tenth of a km.
#define WARNINGS_MAX 10     ///< Weather warnings shown,
#define WARNINGS_LOOKED 200 ///< of so many messages.

/*
 * Where somebody is: the place for the map, and how far from here, but only
 * for who may know where here is.
 */
static void putPlace(const struct httpPage *page, const int32_t latitude,
                     const int32_t longitude, struct httpText *t)
{
    struct position here;

    http_put(t, "<td>");
    httpRow_micro(t, latitude);
    http_put(t, " ");
    httpRow_micro(t, longitude);
    http_put(t, "<td>");
    if ((httpRow_showsPosition(page) == false)
        || (position_get(&here, &state.gps_data, &state.settings)
            == POSITION_NONE))
        return;

    const uint32_t distance = gps_distance(here.latitude, here.longitude,
                                           latitude, longitude)
                            / KM_TENTH;
    http_printf(t, "%lu.%lu km, %u&#176;", (unsigned long)(distance / TENTHS),
                (unsigned long)(distance % TENTHS),
                gps_bearing(here.latitude, here.longitude, latitude,
                            longitude));
}

bool httpHeard_aprsRow(struct httpPage *page, const uint32_t index,
                       struct httpText *t)
{
    struct aprs_station station;

    if (aprsStations_get(index, &station) == false) {
        if (index == 0)
            http_put(t, "<tr><td>Nothing heard yet");
        return false;
    }

    http_put(t, "<tr><td>");
    httpRow_field(t, station.callsign, sizeof(station.callsign));
    http_put(t, "<td>");
    httpRow_age(t, page->now - station.heard);
    if (station.hasPosition)
        putPlace(page, station.latitude, station.longitude, t);
    else
        http_put(t, "<td><td>");
    http_put(t, "<td>");
    httpRow_field(t, station.comment, sizeof(station.comment));
    return true;
}

bool httpHeard_pagerRow(struct httpPage *page, const uint32_t index,
                        struct httpText *t)
{
    struct pocsagPage message;
    char name[POCSAG_RIC_NAME_SIZE];

    (void)page;
    if (pocsagRx_getPage(index, &message) == false) {
        if (index == 0)
            http_put(t, "<tr><td>Nothing received yet");
        return false;
    }

    const datetime_t *time = &message.time;
    http_printf(t, "<tr><td>20%02u-%02d-%02d %02d:%02d<td>%lu ",
                time->year % 100U, time->month, time->date, time->hour,
                time->minute, (unsigned long)message.ric);
    pocsagRx_ricName(message.ric, name, sizeof(name));
    http_putEscaped(t, name);
    http_printf(t, "<td>%u x%u<td>", message.function, message.copies);
    http_putEscaped(t, message.text);
    return true;
}

bool httpHeard_sensorRow(struct httpPage *page, const uint32_t index,
                         struct httpText *t)
{
    struct ookHeard heard;
    char text[OOK_RX_TEXT_SIZE];

    if (ookRx_get(index, &heard) < 0) {
        if (index == 0)
            http_put(t, "<tr><td>Nothing heard: this needs the mode OOK");
        return false;
    }

    ookMessage_describe(&heard.message, text, sizeof(text));
    http_put(t, "<tr><td>");
    http_putEscaped(t, text);
    http_put(t, "<td>");
    httpRow_age(t, page->now - heard.tick);
    http_printf(t, "<td>%u times", heard.repeats);
    return true;
}

bool httpHeard_sondeRow(struct httpPage *page, const uint32_t index,
                        struct httpText *t)
{
    struct sondeHeard heard;
    char text[SONDE_RX_COMMENT_SIZE];

    if (sondeRx_get(index, &heard) < 0) {
        if (index == 0)
            http_put(t, "<tr><td>Nothing heard: this needs the mode SONDE");
        return false;
    }

    http_put(t, "<tr><td>");
    httpRow_field(t, heard.data.serial, sizeof(heard.data.serial));
    http_put(t, "<td>");
    httpRow_age(t, page->now - heard.tick);
    if (heard.data.hasPosition)
        putPlace(page, heard.data.latitude, heard.data.longitude, t);
    else
        http_put(t, "<td><td>");
    sondeRx_describe(&heard.data, text, sizeof(text));
    http_put(t, "<td>");
    http_putEscaped(t, text);
    return true;
}

bool httpHeard_warningRow(struct httpPage *page, const uint32_t index,
                          struct httpText *t)
{
    struct sms_history_entry entry;
    struct sms_history_span span;
    size_t count = 0;

    // cursor: slot to read next; number: messages left to look at
    if (index == 0) {
        if ((sms_history_default_span(&span) < 0) || (span.count == 0)) {
            http_put(t, "<p>None received");
            return false;
        }
        page->cursor = span.newest;
        page->number = (span.count < WARNINGS_LOOKED) ? span.count :
                                                        WARNINGS_LOOKED;
    }

    while ((page->number > 0) && (index < WARNINGS_MAX)) {
        if ((sms_history_default_read_from(page->cursor, true, &entry, 1,
                                           &count)
             < 0)
            || (count == 0))
            break;
        page->number--;
        page->cursor = (entry.slot + SMS_HISTORY_CAPACITY - 1)
                     % SMS_HISTORY_CAPACITY;
        if (entry.transport != SMS_TRANSPORT_WEATHER)
            continue;

        http_put(t, "<p><b>");
        httpRow_minutes(t, entry.minutes);
        http_put(t, "</b> ");
        httpRow_field(t, entry.source_call, sizeof(entry.source_call));
        http_put(t, "<br>");
        entry.text[sizeof(entry.text) - 1] = '\0';
        http_putEscaped(t, entry.text);
        return true;
    }

    http_put(t, (index == 0) ? "<p>None received" : "");
    return false;
}
