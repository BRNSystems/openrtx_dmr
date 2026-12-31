/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_SMS_HISTORY

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "core/msg_contacts.h"
#include "core/state.h"
#include "core/voicePrompts.h"
#include "interfaces/delays.h"
#include "ui/ui_default.h"

/*
 * The box that tells of a message received, docs/specs/message-notice.md. The
 * thread that stores the messages fills it, the one of the UI shows it.
 */

#define NOTICE_TEXT 72       ///< Bytes: more does not fit in the box.
#define NOTICE_SHORT_MS 10000
#define NOTICE_TONE_HZ 1500
#define NOTICE_TONE_TICKS 8  ///< 200 ms.

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static char notice[NOTICE_TEXT]; ///< The newest message.
static uint8_t arrived;          ///< Since the UI looked.
static uint8_t unseen;           ///< Told of, no key pressed since.
static long long shownAt;        ///< Tick, ms.

void _ui_msgArrived(const struct sms_history_entry *entry)
{
    char peer[MSG_ADDRESS_SIZE];

    msgContacts_peer(entry, peer);
    pthread_mutex_lock(&mutex);
    // A call alert or a radio check names its sender already
    if (strstr(entry->text, peer) != NULL)
        snprintf(notice, sizeof(notice), "%s", entry->text);
    else
        snprintf(notice, sizeof(notice), "%s: %s", peer, entry->text);
    if (arrived < UINT8_MAX)
        arrived++;
    pthread_mutex_unlock(&mutex);
}

enum msgNoticeChange _ui_msgNoticeTick(void)
{
    pthread_mutex_lock(&mutex);
    const uint8_t count = arrived;
    arrived = 0;
    pthread_mutex_unlock(&mutex);

    if (count != 0) {
        if (state.settings.msgSound != 0)
            vp_tone(NOTICE_TONE_HZ, NOTICE_TONE_TICKS);
        if (state.settings.msgNotice == MSG_NOTICE_OFF)
            return MSG_NOTICE_SAME;

        unseen = (count < (UINT8_MAX - unseen)) ? (unseen + count) : UINT8_MAX;
        shownAt = getTick();
        return MSG_NOTICE_NEW;
    }

    if ((unseen != 0) && (state.settings.msgNotice == MSG_NOTICE_SHORT)
        && ((getTick() - shownAt) >= NOTICE_SHORT_MS)) {
        unseen = 0;
        return MSG_NOTICE_GONE;
    }

    return MSG_NOTICE_SAME;
}

bool _ui_msgNoticeSeen(void)
{
    const bool shown = (unseen != 0);

    unseen = 0;
    return shown;
}

void _ui_drawMsgNotice(void)
{
    char text[NOTICE_TEXT + 6];

    if (unseen == 0)
        return;

    pthread_mutex_lock(&mutex);
    if (unseen > 1)
        snprintf(text, sizeof(text), "(%u) %s", unseen, notice);
    else
        snprintf(text, sizeof(text), "%s", notice);
    pthread_mutex_unlock(&mutex);
    _ui_drawNoticeBox(text);
}

#endif // CONFIG_SMS_HISTORY
