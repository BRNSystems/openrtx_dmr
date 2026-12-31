/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTTP_SCRIPT_H
#define HTTP_SCRIPT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The scripts in the pages of the radio's web server. Each page has one at
 * most, and the browser runs no other: the page names it by its hash.
 */
enum httpScript {
    HTTP_SCRIPT_NONE = 0,
    HTTP_SCRIPT_LIVE, ///< Loads the rows again every few seconds.
    HTTP_SCRIPT_CHAT, ///< Asks for new lines, sends without a new page.
    HTTP_SCRIPT_GAME, ///< Noughts and crosses.
    HTTP_SCRIPT_NUM,  ///< Number of scripts, not a script.
};

/**
 * @param script: enum httpScript.
 * @return its source, "" for none.
 */
const char *httpScript_source(const uint8_t script);

/**
 * @param script: enum httpScript.
 * @return its SHA-256 in base 64, as the Content-Security-Policy has it. A
 * unit test compares it with the source.
 */
const char *httpScript_hash(const uint8_t script);

#ifdef __cplusplus
}
#endif

#endif // HTTP_SCRIPT_H
