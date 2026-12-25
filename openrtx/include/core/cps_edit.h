/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPS_EDIT_H
#define CPS_EDIT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/cps.h"
#include "core/dcs.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Editing the codeplug on the radio: one description for every field of a
 * channel, a contact or a zone, the checks of a value typed or stepped, and
 * the record operations (find a free slot, delete) on top of the cps_*
 * interface. Calls the codeplug: never from the rtx thread.
 */

#define CPS_EDIT_ZONE_MAX 128 ///< Channels of a zone the editor holds.
#define CPS_EDIT_INPUT_MAX 12 ///< Characters of a typed number, with NUL.
#define CPS_EDIT_TONE_COUNT (1 + CTCSS_FREQ_NUM + (2 * DCS_CODE_NUM))
#define CPS_EDIT_NAME_MAX 16  ///< Characters of a name, as TYT stores.

/**
 * How a field is edited.
 */
enum cpsFieldType {
    CPS_FIELD_TEXT = 0, ///< A name, typed: cpsEdit_checkName().
    CPS_FIELD_NUMBER,   ///< Unsigned decimal from min to max.
    CPS_FIELD_FREQ,     ///< Frequency in Hz, typed in MHz, in the bands.
    CPS_FIELD_ENUM,     ///< Index from 0 to max into choices.
    CPS_FIELD_TONE,     ///< Off, a CTCSS tone or a DCS code, 0 is off.
};

/**
 * One editable field.
 */
struct cpsField {
    const char *label;          ///< Name shown for the field.
    const char *const *choices; ///< Labels of a CPS_FIELD_ENUM, max + 1.
    uint32_t min;               ///< Lowest value of a number.
    uint32_t max;               ///< Highest value of a number or enum.
    uint8_t type;               ///< enum cpsFieldType.
};

/**
 * A frequency range the radio tunes, ends included.
 */
struct cpsBand {
    freq_t min; ///< Lowest frequency, Hz.
    freq_t max; ///< Highest frequency, Hz.
};

/**
 * Kinds of codeplug record.
 */
enum cpsKind {
    CPS_KIND_CHANNEL = 0, ///< channel_t.
    CPS_KIND_CONTACT,     ///< contact_t.
    CPS_KIND_ZONE,        ///< bankHdr_t and its channel list.
};

/**
 * Check a name: 1 to CPS_EDIT_NAME_MAX printable ASCII characters, not
 * only spaces.
 *
 * @param name: the name.
 * @return 0, -EINVAL for an empty or unprintable name, -ERANGE for a name
 * too long.
 */
int cpsEdit_checkName(const char *name);

/**
 * Check that a frequency is in one of the bands.
 *
 * @param freq: the frequency, Hz.
 * @param bands: the bands.
 * @param count: number of bands.
 * @return true if a band holds it.
 */
bool cpsEdit_inBands(const freq_t freq, const struct cpsBand *bands,
                     const size_t count);

/**
 * Value of typed text for a CPS_FIELD_NUMBER (decimal digits) or a
 * CPS_FIELD_FREQ (MHz, digits with at most one '.' and six decimals).
 *
 * @param field: the field.
 * @param text: the text.
 * @param bands: the bands a frequency must be in.
 * @param count: number of bands.
 * @param value: set to the value on success.
 * @return 0, -EINVAL for malformed text or a field not typed, -ERANGE for
 * a number out of min to max or a frequency outside the bands.
 */
int cpsEdit_parse(const struct cpsField *field, const char *text,
                  const struct cpsBand *bands, const size_t count,
                  uint32_t *value);

/**
 * Next or previous value of a CPS_FIELD_NUMBER, CPS_FIELD_ENUM or
 * CPS_FIELD_TONE, wrapping around at both ends. A value out of range
 * restarts from the lowest.
 *
 * @param field: the field.
 * @param value: the current value.
 * @param up: true for the next value.
 * @return the new value.
 */
uint32_t cpsEdit_step(const struct cpsField *field, const uint32_t value,
                      const bool up);

/**
 * Step a frequency up or down; a step leaving the bands is refused.
 *
 * @param freq: the frequency, updated on success.
 * @param step: the step, Hz.
 * @param up: true to step up.
 * @param bands: the bands.
 * @param count: number of bands.
 * @return 0, or -ERANGE with freq unchanged.
 */
int cpsEdit_stepFreq(freq_t *freq, const uint32_t step, const bool up,
                     const struct cpsBand *bands, const size_t count);

/**
 * Text of a value: a number in decimal, a frequency in MHz with three to
 * six decimals, an enum's label, a tone's name or "Off".
 *
 * @param field: the field, not CPS_FIELD_TEXT.
 * @param value: the value.
 * @param buf: destination.
 * @param size: its size.
 */
void cpsEdit_format(const struct cpsField *field, const uint32_t value,
                    char *buf, const size_t size);

/**
 * Value of a CPS_FIELD_TONE: 0 for off, then every CTCSS tone, every DCS
 * code normal, every DCS code inverted.
 *
 * @param enabled: the tone is on.
 * @param type: enum toneType.
 * @param index: index in ctcss_tone[] or dcs_codes[].
 * @return the value, 0 for a tone that does not exist.
 */
uint32_t cpsEdit_toneValue(const bool enabled, const uint8_t type,
                           const uint8_t index);

/**
 * The tone a CPS_FIELD_TONE value names; off gives the first CTCSS tone.
 *
 * @param value: below CPS_EDIT_TONE_COUNT.
 * @param enabled: set to false for off.
 * @param type: set to the enum toneType.
 * @param index: set to the index in ctcss_tone[] or dcs_codes[].
 */
void cpsEdit_toneSet(const uint32_t value, bool *enabled, uint8_t *type,
                     uint8_t *index);

/**
 * Insert a value into a list.
 *
 * @param list: the list.
 * @param count: its length, updated.
 * @param max: its room.
 * @param at: position of the new value, at most *count.
 * @param value: the value.
 * @return 0, or -ENOSPC for a full list.
 */
int cpsEdit_listInsert(uint32_t *list, uint16_t *count, const size_t max,
                       const size_t at, const uint32_t value);

/**
 * Remove a value from a list.
 *
 * @param list: the list.
 * @param count: its length, updated.
 * @param at: position of the value, below *count.
 */
void cpsEdit_listRemove(uint32_t *list, uint16_t *count, const size_t at);

/**
 * Swap a value of a list with the one before or after it; the ends stay.
 *
 * @param list: the list.
 * @param count: its length.
 * @param at: position of the value, below count.
 * @param up: true to move it towards the start.
 * @return its new position.
 */
size_t cpsEdit_listMove(uint32_t *list, const uint16_t count, const size_t at,
                        const bool up);

/**
 * Remove every occurrence of a value from a list.
 *
 * @param list: the list.
 * @param count: its length, updated.
 * @param value: the value.
 * @return the number removed.
 */
size_t cpsEdit_listDrop(uint32_t *list, uint16_t *count, const uint32_t value);

/**
 * Check that a record slot holds a record with a name.
 *
 * @param kind: enum cpsKind.
 * @param pos: the slot.
 * @return true for a used slot.
 */
bool cpsEdit_used(const uint8_t kind, const uint16_t pos);

/**
 * One past the last used slot, looking below the slot count and limit.
 *
 * @param kind: enum cpsKind.
 * @param limit: slots looked at, at most.
 * @return the end, 0 for none used.
 */
uint16_t cpsEdit_end(const uint8_t kind, const uint16_t limit);

/**
 * Slot for a new record: the first unused one, or the slot count, where a
 * codeplug stored packed appends.
 *
 * @param kind: enum cpsKind.
 * @return the slot, or a negative errno value.
 */
int cpsEdit_freeSlot(const uint8_t kind);

/**
 * Read a zone: its header and its channel list.
 *
 * @param pos: the zone.
 * @param header: filled with the name and the count read.
 * @param list: filled with the channel indices.
 * @param max: room in list.
 * @return 0 or a negative errno value.
 */
int cpsEdit_readZone(const uint16_t pos, bankHdr_t *header, uint32_t *list,
                     const size_t max);

/**
 * Delete a record: empty its slot. A deleted channel also leaves every
 * zone it was in.
 *
 * @param kind: enum cpsKind.
 * @param pos: the slot.
 * @return 0 or a negative errno value.
 */
int cpsEdit_delete(const uint8_t kind, const uint16_t pos);

/**
 * A short message for an error of the codeplug or of a check.
 *
 * @param err: negative errno value.
 * @return the message.
 */
const char *cpsEdit_errorText(const int err);

#ifdef __cplusplus
}
#endif

#endif // CPS_EDIT_H
