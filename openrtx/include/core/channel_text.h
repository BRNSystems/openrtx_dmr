/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CHANNEL_TEXT_H
#define CHANNEL_TEXT_H

#include <stddef.h>
#include "core/cps.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A channel as named text fields, for the configuration files
 * (docs/specs/config-files.md): the [vfo_a] and [vfo_b] sections of
 * settings.ini and the columns of channels.csv use the same names and
 * values. Fields a mode does not use are written empty.
 *
 * Values: name and descr as text; mode by name (fm, dmr, m17, ...); rx_hz
 * and tx_hz in Hz; bandwidth_khz 12.5 or 25; power_mw; rx_only 0 or 1;
 * rx_tone and tx_tone "off", a CTCSS tone in Hz ("88.5") or a DCS code
 * ("D023N", "D023I" inverted); rx_cc, tx_cc 0-15 and timeslot 1-2 for DMR;
 * rx_can, tx_can 0-15 for M17; contact a contact index; scan_list and
 * group_list their indices.
 */

#define CHTEXT_VALUE_MAX 40 ///< Bytes of a formatted value, with the NUL.

/**
 * @return number of fields.
 */
size_t chtext_count(void);

/**
 * @param field: below chtext_count().
 * @return its name.
 */
const char *chtext_name(const size_t field);

/**
 * Find a field by name.
 *
 * @param name: the name, not NUL terminated.
 * @param len: its length.
 * @return the field, or chtext_count() for an unknown name.
 */
size_t chtext_find(const char *name, const size_t len);

/**
 * Write a field's value: empty for a field the channel's mode does not use.
 *
 * @param ch: the channel.
 * @param field: below chtext_count().
 * @param buf: room for CHTEXT_VALUE_MAX bytes.
 */
void chtext_format(const channel_t *ch, const size_t field, char *buf);

/**
 * Set a field from its text. An empty value leaves the field as it is.
 *
 * @param ch: the channel.
 * @param field: below chtext_count().
 * @param value: the text, not NUL terminated.
 * @param len: its length.
 * @return 0, -EINVAL for malformed text, -ERANGE for a value out of range.
 */
int chtext_parse(channel_t *ch, const size_t field, const char *value,
                 const size_t len);

/**
 * @param mode: enum opmode.
 * @return its lower case name, "" for an unknown mode.
 */
const char *chtext_modeName(const uint8_t mode);

#ifdef __cplusplus
}
#endif

#endif // CHANNEL_TEXT_H
