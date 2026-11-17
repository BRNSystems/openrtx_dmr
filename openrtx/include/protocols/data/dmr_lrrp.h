/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_LRRP_H
#define DMR_LRRP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR position reports: Motorola LRRP (Location Request/Response Protocol),
 * a binary token document in a UDP datagram to port 4001. BrandMeister
 * forwards them to APRS-IS when sent as a private call to its APRS gateway,
 * dmrLrrp_aprsGateway().
 *
 * Reports sent are Triggered Location Reports, as RadioFoundry sends them
 * successfully to BrandMeister: a request ID, the time, the position with a
 * radius, the speed and the direction. Reports received may be any of the
 * location report documents, with a 2D or 3D position.
 */

#define DMR_LRRP_PORT 4001      ///< UDP port of LRRP.
#define DMR_LRRP_DOC_MAX 48     ///< Longest report built.
#define DMR_LRRP_UNKNOWN 0xFFFF ///< Speed or course not known.

/**
 * A position, as the GPS gives it.
 */
struct dmrPosition {
    int32_t latitude;  ///< Millionths of a degree, north positive.
    int32_t longitude; ///< Millionths of a degree, east positive.
    uint16_t speed;    ///< km/h, or DMR_LRRP_UNKNOWN.
    uint16_t course;   ///< Degrees from true north, or DMR_LRRP_UNKNOWN.
    uint16_t year;     ///< UTC time of the fix; year 0 if not known.
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
};

/**
 * Build a position report document.
 *
 * @param pos: position.
 * @param doc: destination, DMR_LRRP_DOC_MAX bytes long.
 * @return document length.
 */
size_t dmrLrrp_encodeReport(const struct dmrPosition *pos, uint8_t *doc);

/**
 * Read a received location report document.
 *
 * @param doc: document, the payload of a UDP datagram to DMR_LRRP_PORT.
 * @param len: its length.
 * @param pos: filled with the position; speed, course and time when given.
 * @return true if the document is a location report with a position.
 */
bool dmrLrrp_decodeReport(const uint8_t *doc, const size_t len,
                          struct dmrPosition *pos);

/**
 * Write a position as text, for the inbox: "50.89123N 15.21345E 4km/h 324deg",
 * speed and course only when known. Uses no printf, and so little stack.
 *
 * @param pos: position.
 * @param out: destination.
 * @param size: size of out.
 */
void dmrLrrp_format(const struct dmrPosition *pos, char *out,
                    const size_t size);

/**
 * BrandMeister's APRS gateway for a DMR ID: MCC999, MCC being the first
 * three digits of a seven-digit DMR ID.
 *
 * @param id: own DMR ID.
 * @return the gateway ID, 0 if id is not seven digits.
 */
uint32_t dmrLrrp_aprsGateway(const uint32_t id);

#ifdef __cplusplus
}
#endif

#endif // DMR_LRRP_H
