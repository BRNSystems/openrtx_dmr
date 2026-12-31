/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/code_squelch.h"

#include <string.h>
#include <strings.h>
#include "core/selcall.h"
#include "core/utils.h"
#include "protocols/data/dtmf.h"

static const uint32_t HOLD_MS[] = { 10000, 30000, 60000, 300000 };

_Static_assert(ARRAY_SIZE(HOLD_MS) == CODE_SQL_HOLD_NUM, "a time is missing");

static bool pendingCall; ///< One byte, set by one thread, cleared by another.

bool codeSquelch_matches(const uint8_t mode, const bool tones,
                         const char *heard, const char *wanted)
{
    const size_t heardLength = strlen(heard);
    const size_t length = strlen(wanted);

    if (tones)
        return (mode == CODE_SQL_SELCALL) && (length == SELCALL_DIGITS)
            && (strcmp(heard, wanted) == 0);

    // The code may come after other digits, as the ID of the caller
    if ((mode != CODE_SQL_DTMF) || !dtmf_valid(wanted, length)
        || (heardLength < length))
        return false;

    return strcasecmp(&heard[heardLength - length], wanted) == 0;
}

void codeSquelch_open(struct codeSquelch *sql, const uint32_t now)
{
    sql->open = true;
    sql->openAt = now;
}

bool codeSquelch_update(struct codeSquelch *sql, const uint8_t mode,
                        const uint8_t hold, const bool signal,
                        const uint32_t now)
{
    if ((mode == CODE_SQL_OFF) || (mode >= CODE_SQL_NUM)) {
        sql->open = false;
        return true;
    }

    const uint32_t time = HOLD_MS[(hold < CODE_SQL_HOLD_NUM) ? hold : 0];
    if (sql->open && !signal && ((now - sql->openAt) >= time))
        sql->open = false;
    if (sql->open && signal)
        sql->openAt = now;

    return sql->open;
}

void codeSquelch_postCall(void)
{
    pendingCall = true;
}

bool codeSquelch_takeCall(void)
{
    const bool call = pendingCall;

    if (call)
        pendingCall = false;

    return call;
}
