/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CODE_SQUELCH_H
#define CODE_SQUELCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Code squelch of FM (docs/specs/code-squelch.md): the speaker stays silent
 * until a station sends the own 5-tone ID or a DTMF code, then every signal is
 * heard until none came for some time. An own transmission opens it too, for
 * the answer. Pure logic; the FM OpMode owns the state.
 */

#define DTMF_CODE_MAX 8 ///< Digits of the DTMF code.

/**
 * What opens the squelch, settings_t.codeSql.
 */
enum codeSqlMode {
    CODE_SQL_OFF = 0, ///< Nothing needed.
    CODE_SQL_SELCALL, ///< The own 5-tone ID.
    CODE_SQL_DTMF,    ///< The DTMF code.
    CODE_SQL_NUM,     ///< Number of choices, not a choice.
};

/**
 * Time it stays open without a signal, settings_t.codeSqlHold.
 */
enum codeSqlHold {
    CODE_SQL_HOLD_10S = 0,
    CODE_SQL_HOLD_30S,
    CODE_SQL_HOLD_1MIN,
    CODE_SQL_HOLD_5MIN,
    CODE_SQL_HOLD_NUM, ///< Number of choices, not a choice.
};

/**
 * State of the code squelch, all zero at the start.
 */
struct codeSquelch {
    uint32_t openAt; ///< Last signal or code while open, ms.
    bool open;       ///< Signals are heard.
};

/**
 * Check a code received.
 *
 * @param mode: enum codeSqlMode.
 * @param tones: heard is a 5-tone ID, else DTMF digits.
 * @param heard: ID, or the last digits received.
 * @param wanted: own ID or code; an empty or invalid one never matches.
 * @return true if it opens the squelch.
 */
bool codeSquelch_matches(const uint8_t mode, const bool tones,
                         const char *heard, const char *wanted);

/**
 * Open it: the code was heard, or the radio transmits.
 *
 * @param sql: state.
 * @param now: ms, any epoch.
 */
void codeSquelch_open(struct codeSquelch *sql, const uint32_t now);

/**
 * Follow the time. Call at every step while receiving.
 *
 * @param sql: state.
 * @param mode: enum codeSqlMode.
 * @param hold: enum codeSqlHold.
 * @param signal: a signal is received.
 * @param now: ms, the epoch of codeSquelch_open().
 * @return true if a signal may be heard.
 */
bool codeSquelch_update(struct codeSquelch *sql, const uint8_t mode,
                        const uint8_t hold, const bool signal,
                        const uint32_t now);

/**
 * Tell the user interface that the code was received. From the rtx thread.
 */
void codeSquelch_postCall(void);

/**
 * @return true once after each codeSquelch_postCall(). From the UI thread.
 */
bool codeSquelch_takeCall(void);

#ifdef __cplusplus
}
#endif

#endif // CODE_SQUELCH_H
