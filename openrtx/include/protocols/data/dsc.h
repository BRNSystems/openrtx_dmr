/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSC_H
#define DSC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Digital selective calls of the marine VHF band and the ship's
 * identification of the inland waterways, ATIS (docs/specs/marine.md).
 */

#define DSC_SYMBOL_BITS 10U  ///< Bits of a symbol on the air.
#define DSC_SYMBOL_BAD 0xFFU ///< Symbol received with errors.
#define DSC_CALL_MAX 40U     ///< Symbols of a call kept, the longest has 31.
#define DSC_ID_SIZE 11U      ///< An identity of 9 digits, 10 for ATIS, and NUL.

/**
 * Which calls are shown, settings_t.marineRx.
 */
enum marineRx {
    MARINE_RX_OFF = 0, ///< None.
    MARINE_RX_DSC,     ///< Digital selective calls.
    MARINE_RX_ATIS,    ///< Identification after an over.
    MARINE_RX_BOTH,    ///< Both.
    MARINE_RX_NUM,     ///< Number of choices, not a choice.
};

/**
 * Format specifiers.
 */
enum dscFormat {
    DSC_FORMAT_AREA = 102,
    DSC_FORMAT_DISTRESS = 112,
    DSC_FORMAT_GROUP = 114,
    DSC_FORMAT_ALL = 116,
    DSC_FORMAT_SHIP = 120,
    DSC_FORMAT_ATIS = 121,
    DSC_FORMAT_AUTOMATIC = 123,
};

/**
 * Categories.
 */
enum dscCategory {
    DSC_CATEGORY_ROUTINE = 100,
    DSC_CATEGORY_SAFETY = 108,
    DSC_CATEGORY_URGENCY = 110,
    DSC_CATEGORY_DISTRESS = 112,
};

/**
 * First telecommands with a meaning here.
 */
enum dscCommand {
    DSC_COMMAND_UNABLE = 104,
    DSC_COMMAND_DISTRESS_ACK = 110,
    DSC_COMMAND_DISTRESS_RELAY = 112,
    DSC_COMMAND_TEST = 118,
    DSC_COMMAND_POSITION = 121,
    DSC_COMMAND_NONE = 126,
};

/**
 * Ends of a sequence.
 */
enum dscEnd {
    DSC_END_REQUEST = 117, ///< An acknowledgement is asked for.
    DSC_END_ANSWER = 122,  ///< It is one.
    DSC_END_OTHER = 127,
};

/**
 * What a call says. An identity that is not there is empty.
 */
struct dscCall {
    int32_t latitude;           ///< Microdegrees, north positive.
    int32_t longitude;          ///< Microdegrees, east positive.
    uint16_t channel;           ///< Channel proposed, 0 for none.
    uint8_t format;             ///< enum dscFormat.
    uint8_t category;           ///< enum dscCategory.
    uint8_t command;            ///< First telecommand, enum dscCommand.
    uint8_t nature;             ///< Nature of distress, 100 to 112, or 0.
    uint8_t end;                ///< enum dscEnd.
    uint8_t hour;               ///< Time of the position, UTC.
    uint8_t minute;             ///< Likewise.
    bool hasPosition;           ///< latitude and longitude are valid.
    bool hasTime;               ///< hour and minute are valid.
    char self[DSC_ID_SIZE];     ///< Who sends it.
    char address[DSC_ID_SIZE];  ///< Who is called: a station or a group.
    char distress[DSC_ID_SIZE]; ///< Who is in distress, if another one.
};

/**
 * Read a symbol.
 *
 * @param bits: the ten bits, the first one received highest.
 * @return 0 to 127, DSC_SYMBOL_BAD if its check bits are wrong.
 */
uint8_t dsc_symbol(const uint16_t bits);

/**
 * Put a call together from its two copies.
 *
 * @param first: symbols from the first format specifier on, as sent first.
 * @param second: the same from the repetition.
 * @param count: symbols in each.
 * @param call: filled with the call, from the second format specifier to
 * the end of sequence; room for count symbols.
 * @return number of symbols in call, -EAGAIN if its end is not there yet,
 * -EBADMSG if its error check fails.
 */
int dsc_assemble(const uint8_t *first, const uint8_t *second,
                 const size_t count, uint8_t *call);

/**
 * Read a call.
 *
 * @param symbols: symbols from the format specifier to the end of sequence.
 * @param count: number of them.
 * @param call: filled with what it says.
 * @return 0, -EBADMSG for a call that is none of the known ones.
 */
int dsc_parse(const uint8_t *symbols, const size_t count, struct dscCall *call);

/**
 * @return true for a call about a distress.
 */
bool dsc_isDistress(const struct dscCall *call);

/**
 * Describe a call, without its sender.
 *
 * @param call: the call.
 * @param text: filled with the text.
 * @param size: size of text, 68 is enough.
 */
void dsc_describe(const struct dscCall *call, char *text, const size_t size);

#ifdef __cplusplus
}
#endif

#endif // DSC_H
