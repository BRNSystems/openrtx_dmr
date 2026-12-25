/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <pthread.h>
#include <string.h>
#include "core/hostlink_m17.h"
#include "core/event.h"
#include "core/state.h"
#include "core/ui.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#ifdef CONFIG_M17_DEST
#include "core/m17_dest.h"
#endif

#define CALL_BYTES 10 ///< Callsign fields of the status, NUL padded.

/*
 * Release the state and have the UI pass the change to the rtx thread.
 */
static void stateChanged(void)
{
    pthread_mutex_unlock(&state_mutex);
    ui_pushEvent(EVENT_HOST, 0);
}

static int m17Status(uint8_t *resp, size_t *respLen)
{
    struct rtxM17Status st;
    rtx_getM17Status(&st);

    memset(resp, 0, HOSTLINK_M17_STATUS_BYTES);
    pthread_mutex_lock(&state_mutex);
#ifdef CONFIG_M17_BERT
    resp[0] = state.m17BertMode;
#endif
    memcpy(resp + 28, state.settings.m17_dest, CALL_BYTES - 1);
    resp[38] = state.settings.m17CmdSend;
    resp[39] = state.settings.m17CmdLength;
    resp[40] = state.settings.m17BusyWait;
    pthread_mutex_unlock(&state_mutex);

    resp[1] = st.bertLocked;
    putLe32(resp + 2, st.bertFrames);
    putLe32(resp + 6, st.bertBits);
    putLe32(resp + 10, st.bertErrors);
    putLe32(resp + 14, st.bertCorrected);
    memcpy(resp + 18, st.lastHeard, CALL_BYTES - 1);
    *respLen = HOSTLINK_M17_STATUS_BYTES;

    return 0;
}

#ifdef CONFIG_M17_BERT
static int m17Bert(const uint8_t *arg, const size_t len, const bool clear)
{
    if (clear ? (len != 0) : ((len != 1) || (arg[0] > M17_BERT_TX)))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    if (clear)
        state.m17BertGen++;
    else
        state.m17BertMode = arg[0];
    stateChanged();

    return 0;
}
#endif

#ifdef CONFIG_M17_DEST
/*
 * Command u8 (enum m17DestCommand), when u8 (enum hostlinkM17When), then
 * for a link the module letter and the reflector name.
 */
static int m17SendCommand(const uint8_t *arg, const size_t len)
{
    if ((len < 2) || (arg[0] >= M17_CMD_COUNT)
        || (arg[1] > HOSTLINK_M17_AS_SETTING))
        return -EINVAL;

    const uint8_t command = arg[0];
    struct m17Dest refl = { 0 };
    char text[M17_DEST_CALL_SIZE];

    if (command == M17_CMD_LINK) {
        const size_t nameLen = len - 3;
        if ((len < 4) || (nameLen > M17_DEST_NAME_MAX))
            return -EINVAL;

        refl.module = arg[2];
        memcpy(refl.call, arg + 3, nameLen);
    }

    if (m17dest_commandText(command, &refl, text) < 0)
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    if ((state.channel.mode != OPMODE_M17) || state.txDisable
        || state.uiTxDisable
        || state.channel.rx_only) {
        pthread_mutex_unlock(&state_mutex);
        return -EPERM;
    }

    bool now = arg[1] == HOSTLINK_M17_NOW;
    if (arg[1] == HOSTLINK_M17_AS_SETTING)
        now = state.settings.m17CmdSend == M17_CMD_SEND_NOW;

    // Echo needs speech: always on the next PTT
    state_m17Command(text, now && (command != M17_CMD_ECHO));
    stateChanged();

    return 0;
}
#endif

static int m17SetDest(const uint8_t *arg, const size_t len)
{
    if (len > (CALL_BYTES - 1))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    memset(state.settings.m17_dest, 0, CALL_BYTES);
    memcpy(state.settings.m17_dest, arg, len);
    stateChanged();

    return 0;
}

static int m17Settings(const uint8_t *arg, const size_t len)
{
    if ((len != 3) || (arg[0] > M17_CMD_SEND_NOW)
        || (arg[1] > M17_CMD_LENGTH_25) || (arg[2] > M17_BUSY_WAIT_10S))
        return -EINVAL;

    pthread_mutex_lock(&state_mutex);
    state.settings.m17CmdSend = arg[0];
    state.settings.m17CmdLength = arg[1];
    state.settings.m17BusyWait = arg[2];
    stateChanged();

    return 0;
}

int hostlink_m17Command(const uint8_t *arg, const size_t len, uint8_t *resp,
                        size_t *respLen)
{
    *respLen = 0;
    if (len < 1)
        return -EINVAL;

    const uint8_t *opArg = arg + 1;
    const size_t opLen = len - 1;

    switch (arg[0]) {
        case HOSTLINK_M17_STATUS:
            return (opLen == 0) ? m17Status(resp, respLen) : -EINVAL;
#ifdef CONFIG_M17_BERT
        case HOSTLINK_M17_BERT:
            return m17Bert(opArg, opLen, false);
        case HOSTLINK_M17_BERT_CLEAR:
            return m17Bert(opArg, opLen, true);
#endif
#ifdef CONFIG_M17_DEST
        case HOSTLINK_M17_COMMAND:
            return m17SendCommand(opArg, opLen);
#endif
        case HOSTLINK_M17_DEST:
            return m17SetDest(opArg, opLen);
        case HOSTLINK_M17_SETTINGS:
            return m17Settings(opArg, opLen);
        default:
            return (arg[0] <= HOSTLINK_M17_SETTINGS) ? -ENOTSUP : -EINVAL;
    }
}
