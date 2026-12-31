/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_PARROT

#include "core/gateway.h"
#include "core/event.h"
#include "core/log.h"
#include "core/msg_contacts.h"
#include "core/msg_crypt.h"
#include "core/relay_tx.h"
#ifdef CONFIG_SATELLITES
#include "core/sat_track.h"
#endif
#include "core/state.h"
#include "interfaces/cps_io.h"
#include "protocols/data/aprs.h"
#include "protocols/data/pocsag.h"
#include "rtx/rtx.h"
#include "core/ui.h"
#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MARK '>'
#define WAITING_MAX 4       ///< Messages that wait.
#define MAX_AGE_MS 120000   ///< Each of them this long.
#define MEMORY_MS 600000    ///< How long a text sent on is kept for.
#define PART_MIN 6          ///< Shorter texts are in others by chance.
#define RETRY_MS 10000      ///< After a channel that was not quiet.
#define SETTLE_MS 500       ///< From the change of mode to the first look.
#define LISTEN_MS 5000      ///< For a quiet channel, then back.
#define SEND_MS 30000       ///< The transmission is over by then.
#define ENCRYPTED "~E"      ///< Start of a frame of core/msg_crypt.h.
#define ACK_TEXT "ACK of #" ///< What a mesh acknowledgement reads.

enum gatewayState {
    GATEWAY_HOME = 0,
    GATEWAY_LISTENING, ///< In the other mode, for a quiet channel.
    GATEWAY_SENDING,
};

struct waiting {
    struct sms_history_entry entry;
    uint32_t at; ///< Received, tick in ms.
};

/**
 * The gateway, on the heap while it is on.
 */
struct gateway {
    struct gatewayMemory memory;
    struct waiting queue[WAITING_MAX]; ///< The first count, oldest first.
    struct msgContact to;              ///< Whom the oldest goes to.
    channel_t home;                    ///< Channel to go back to.
    channel_t away;                    ///< The one sent on.
    uint32_t since;                    ///< Of the state, tick in ms.
    uint32_t retryAt;                  ///< Not before, once retry is set.
    uint32_t txGeneration;             ///< smsTxGeneration at the request.
    uint8_t count;
    uint8_t state;                     ///< enum gatewayState.
    uint8_t returnMode;                ///< smsReturnMode of the user.
    bool retry;
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct gateway *gw; ///< Its queue under the mutex.
static bool away;          ///< Not on the channel of the user, state_mutex.

/*
 * Loops
 */

bool gateway_isMarked(const char *text)
{
    size_t len = 0;

    if (text[0] != MARK)
        return false;

    while (isalnum((unsigned char)text[1 + len]) || (text[1 + len] == '-')
           || (text[1 + len] == '/'))
        len++;

    return (len > 0) && (len < MSG_ADDRESS_SIZE) && (text[1 + len] == ' ');
}

bool gateway_isRepeat(const struct gatewayMemory *mem, const char *text,
                      const char *from, const uint32_t now)
{
    for (size_t i = 0; i < GATEWAY_MEMORY; i++) {
        const char *sent = mem->sent[i].text;

        if ((sent[0] == '\0') || ((now - mem->sent[i].at) >= MEMORY_MS))
            continue;
        if ((strcmp(sent, text) == 0) && (strcmp(mem->sent[i].from, from) == 0))
            return true;
        if ((strlen(sent) >= PART_MIN) && (strstr(text, sent) != NULL))
            return true;
    }

    return false;
}

static void remember(const struct sms_history_entry *entry, const char *from,
                     const uint32_t now)
{
    struct gatewayMemory *mem = &gw->memory;

    memcpy(mem->sent[mem->next].text, entry->text, SMS_HISTORY_TEXT_SIZE);
    strcpy(mem->sent[mem->next].from, from);
    mem->sent[mem->next].at = now;
    mem->next = (mem->next + 1) % GATEWAY_MEMORY;
}

/*
 * Messages
 */

static uint8_t modeOf(const uint8_t transport)
{
    switch (transport) {
        case SMS_TRANSPORT_POCSAG:
            return OPMODE_POCSAG;
        case SMS_TRANSPORT_RTTY:
            return OPMODE_RTTY;
        case SMS_TRANSPORT_APRS:
            return OPMODE_APRS;
        case SMS_TRANSPORT_M17:
        case SMS_TRANSPORT_MESH:
            return OPMODE_M17;
        default:
            return (sms_history_dmrFormat(transport) >= 0) ? OPMODE_DMR :
                                                             OPMODE_NONE;
    }
}

/*
 * The own callsign, with any suffix, or the own ID.
 */
static bool isOwn(const struct sms_history_entry *entry)
{
    const char *own = state.settings.callsign;
    const size_t len = strlen(own);

    if (msgContacts_callsignAddress(entry->transport))
        return (len != 0) && (strncmp(entry->source_call, own, len) == 0)
            && !isalnum((unsigned char)entry->source_call[len]);

    return (sms_history_dmrFormat(entry->transport) >= 0)
        && (entry->source == state.settings.dmr_id);
}

static bool isWorth(const struct sms_history_entry *entry)
{
    const bool isDmr = sms_history_dmrFormat(entry->transport) >= 0;

    if ((entry->flags != 0) || (entry->text[0] == '\0')
        || (modeOf(entry->transport) == OPMODE_NONE) || isOwn(entry)
        || gateway_isMarked(entry->text)
        || (strncmp(entry->text, ENCRYPTED, strlen(ENCRYPTED)) == 0))
        return false;
    // Positions other stations send to an APRS gateway are not for us
    if (isDmr && (entry->destination != state.settings.dmr_id))
        return false;

    return (entry->transport != SMS_TRANSPORT_MESH)
        || (strncmp(entry->text, ACK_TEXT, strlen(ACK_TEXT)) != 0);
}

void gateway_received(const struct sms_history_entry *entry, const uint32_t now)
{
    if (isWorth(entry) == false)
        return;

    pthread_mutex_lock(&mutex);
    if ((gw != NULL) && (gw->count < WAITING_MAX)) {
        gw->queue[gw->count].entry = *entry;
        gw->queue[gw->count].at = now;
        gw->count++;
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * Drop the oldest message, done with or given up.
 */
static void next(void)
{
    pthread_mutex_lock(&mutex);
    gw->count--;
    memmove(&gw->queue[0], &gw->queue[1], gw->count * sizeof(gw->queue[0]));
    pthread_mutex_unlock(&mutex);
    gw->retry = false;
}

/*
 * As msgCrypt_seal() decides it: the address may stand in the contacts twice,
 * or in a line that could not be read.
 */
static bool mayHaveKey(const struct msgContacts *list,
                       const struct msgContact *c)
{
    const char *key = msgCrypt_keyOf(list, c->transport, c->address);

    return (list->skipped != 0) || ((key != NULL) && (key[0] != '\0'));
}

/*
 * The first contact with the name of the gateway in another mode than the
 * message came in. Mesh and RTTY are not sent to.
 */
static int findContact(const uint8_t from)
{
    struct msgContacts list;
    int ret = msgContacts_load(&list, NULL);

    if (ret < 0)
        list.count = 0;
    ret = -ENOENT;
    for (size_t i = 0; (ret != 0) && (i < list.count); i++) {
        const struct msgContact *c = &list.contact[i];
        if ((strcasecmp(c->name, GATEWAY_CONTACT) != 0)
            || (c->transport == SMS_TRANSPORT_MESH)
            || (c->transport == SMS_TRANSPORT_RTTY)
            || (modeOf(c->transport) == modeOf(from)))
            continue;
        // Its texts may not go out in clear, and ours are too long
        if ((state.settings.msgEncrypt != 0) && mayHaveKey(&list, c))
            continue;
        gw->to = *c;
        ret = 0;
    }
    msgContacts_free(&list);

    return ret;
}

static size_t textMax(const uint8_t transport)
{
    switch (transport) {
        case SMS_TRANSPORT_POCSAG:
            return POCSAG_MAX_MESSAGE_LENGTH;
        case SMS_TRANSPORT_APRS:
            return APRS_MESSAGE_MAX_LENGTH;
        default:
            return M17_SMS_TEXT_MAX; // DMR has the same
    }
}

/*
 * Time on the air of the longest message, ms.
 */
static uint32_t airtimeOf(const uint8_t transport)
{
    switch (transport) {
        case SMS_TRANSPORT_POCSAG:
            return 5000;
        case SMS_TRANSPORT_APRS:
        case SMS_TRANSPORT_M17:
            return 2000;
        default:
            return 4000;
    }
}

/*
 * Changing the channel
 */

/*
 * The channel for the contact: the memory channel set, or this one in the
 * other mode. Under the state mutex.
 */
static int chooseChannel(channel_t *channel)
{
    const uint16_t number = state.settings.gatewayChannel;
    const uint8_t mode = modeOf(gw->to.transport);

    *channel = state.channel;
    if ((number != 0) && (cps_readChannel(channel, number - 1) != 0))
        return -ENOENT;
    // Its colour code and timeslot
    if ((mode == OPMODE_DMR) && !rtx_isDmrMode(channel->mode))
        return -EINVAL;
    if (channel->rx_only)
        return -EPERM;

    if (mode != OPMODE_DMR)
        channel->mode = mode;
    return 0;
}

/*
 * A message of the user that its mode has not begun with. Not inlined:
 * the copy of the status is large.
 */
static bool __attribute__((noinline)) userSends(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    return (state.smsTxRequest != SMS_TX_REQUEST_NONE)
        || (status.smsTxRequest != SMS_TX_REQUEST_NONE);
}

/*
 * The Doppler shift of a satellite is added to the channel in use, whichever.
 */
static bool isShifted(void)
{
#ifdef CONFIG_SATELLITES
    return satTrack_running();
#else
    return false;
#endif
}

static int leaveHome(const uint32_t now)
{
    pthread_mutex_lock(&state_mutex);
    // Now that the user can change nothing
    const bool isFree = (relayTx_allowed() == 0) && !isShifted()
                     && !userSends();
    const int ret = isFree ? chooseChannel(&gw->away) : -EBUSY;
    if (ret == 0) {
        away = true;
        gw->home = state.channel;
        gw->returnMode = state.smsReturnMode;
        state.channel = gw->away;
        // The UI goes back to it as well once a message is sent
        state.smsReturnMode = gw->home.mode;
        gw->state = GATEWAY_LISTENING;
        gw->since = now;
    }
    pthread_mutex_unlock(&state_mutex);
    if (ret != 0)
        return ret;

    ui_pushEvent(EVENT_HOST, 0);
    return 0;
}

/*
 * Back to the channel left, unless the user has changed it meanwhile. Under
 * the state mutex.
 */
static bool restore(void)
{
    const channel_t *ch = &state.channel;
    const bool ours = away && (ch->rx_frequency == gw->away.rx_frequency)
                   && (ch->tx_frequency == gw->away.tx_frequency)
                   && ((ch->mode == gw->away.mode)
                       || (ch->mode == gw->home.mode));

    if (ours) {
        state.channel = gw->home;
        // A message of the user may still have the UI go back; in one and
        // the same mode it would do so for ours
        if (gw->home.mode != gw->away.mode)
            state.smsReturnMode = gw->returnMode;
    }
    if (away && (gw->state == GATEWAY_SENDING)) {
        state.smsTxRequest = SMS_TX_REQUEST_NONE;
        rtx_requestSmsTx(SMS_TX_REQUEST_CANCEL);
    }
    away = false;

    return ours;
}

static void goHome(void)
{
    pthread_mutex_lock(&state_mutex);
    const bool ours = restore();
    pthread_mutex_unlock(&state_mutex);

    if (ours)
        ui_pushEvent(EVENT_HOST, 0);
    gw->state = GATEWAY_HOME;
}

static bool userMoved(void)
{
    return (state.channel.rx_frequency != gw->away.rx_frequency)
        || (state.channel.mode != gw->away.mode);
}

/*
 * Sending
 */

/*
 * Give the message to its mode, as the messenger does, but without lifting
 * a TX inhibit. Not on the channel of the user, if it was given back.
 */
static void request(const char *text)
{
    const struct msgContact *to = &gw->to;
    const uint32_t number = strtoul(to->address, NULL, 10);

    (void)number;
    pthread_mutex_lock(&state_mutex);
    if (away == false) {
        pthread_mutex_unlock(&state_mutex);
        return;
    }
    gw->state = GATEWAY_SENDING;
    switch (modeOf(to->transport)) {
#ifdef CONFIG_M17
        case OPMODE_M17:
            memset(state.m17SmsDestination, 0, sizeof(state.m17SmsDestination));
            strncpy(state.m17SmsDestination, to->address,
                    sizeof(state.m17SmsDestination) - 1);
            memset(state.m17SmsText, 0, sizeof(state.m17SmsText));
            strncpy(state.m17SmsText, text, sizeof(state.m17SmsText) - 1);
            state.smsTxRequest = SMS_TX_REQUEST_M17;
            break;
#endif
#ifdef CONFIG_DMR
        case OPMODE_DMR:
            state.dmrSmsDestination = number;
            state.dmrSmsFormat = sms_history_dmrFormat(to->transport);
            memset(state.dmrSmsText, 0, sizeof(state.dmrSmsText));
            strncpy(state.dmrSmsText, text, sizeof(state.dmrSmsText) - 1);
            state.smsTxRequest = SMS_TX_REQUEST_DMR;
            break;
#endif
        default:
            state.messengerDestination = number;
            strncpy(state.messengerDestinationCall, to->address,
                    sizeof(state.messengerDestinationCall) - 1);
            memset(state.messengerText, 0, sizeof(state.messengerText));
            strncpy(state.messengerText, text, sizeof(state.messengerText) - 1);
            state.smsTxRequest = (to->transport == SMS_TRANSPORT_APRS) ?
                                     SMS_TX_REQUEST_APRS :
                                     SMS_TX_REQUEST_POCSAG;
            break;
    }
    pthread_mutex_unlock(&state_mutex);
    ui_pushEvent(EVENT_HOST, 0);
}

/*
 * Not inlined: the copy of the status is large.
 */
static uint32_t __attribute__((noinline)) txGeneration(void)
{
    const rtxStatus_t status = rtx_getCurrentStatus();

    return status.smsTxGeneration;
}

static void send(const uint32_t now)
{
    const struct sms_history_entry *entry = &gw->queue[0].entry;
    char text[SMS_HISTORY_TEXT_SIZE + MSG_ADDRESS_SIZE + 2];
    char from[MSG_ADDRESS_SIZE];

    msgContacts_peer(entry, from);
    snprintf(text, sizeof(text), "%c%s %s", MARK, from, entry->text);
    text[textMax(gw->to.transport)] = '\0';

    remember(entry, from, now);
    gw->txGeneration = txGeneration();
    gw->since = now;
    request(text);
    log_write(LOG_LEVEL_INFO, "gateway", "%s to %s", from, gw->to.address);
}

/*
 * The work of each state
 */

static void atHome(const uint32_t now)
{
    if (gw->count == 0)
        return;

    const struct waiting *oldest = &gw->queue[0];
    char from[MSG_ADDRESS_SIZE];
    msgContacts_peer(&oldest->entry, from);
    if (((int32_t)(now - oldest->at) >= MAX_AGE_MS)
        || gateway_isRepeat(&gw->memory, oldest->entry.text, from, now)) {
        next();
        return;
    }

    if ((gw->retry && ((int32_t)(now - gw->retryAt) < 0))
        || (relayTx_allowed() != 0) || relayTx_active() || !relayTx_quiet(now))
        return;

    int ret = findContact(oldest->entry.transport);
    if (ret == 0)
        ret = leaveHome(now);
    if ((ret != 0) && (ret != -EBUSY)) {
        log_write(LOG_LEVEL_WARN, "gateway", "no contact or channel for %s",
                  from);
        next();
    }
}

static void listen(const uint32_t now)
{
    if (userMoved()) {
        goHome();
        return;
    }
    if ((now - gw->since) < SETTLE_MS)
        return;

    if ((relayTx_allowed() != 0) || ((now - gw->since) >= LISTEN_MS)) {
        goHome();
        gw->retry = true;
        gw->retryAt = now + RETRY_MS;
        return;
    }
    if (relayTx_quiet(now) == false)
        return;

    if (relayTx_claim(airtimeOf(gw->to.transport), now) != 0) {
        // The share of time is used up: what waits would only add to it
        goHome();
        next();
        return;
    }
    send(now);
}

static void watch(const uint32_t now)
{
    const bool late = (now - gw->since) >= SEND_MS;

    if (rtx_isTransmitting() && !late)
        return;
    if (!late && (txGeneration() == gw->txGeneration))
        return;

    goHome();
    next();
}

/*
 * The channel was given back by gateway_comeBack().
 */
static void taken(const uint32_t now)
{
    const bool listening = (gw->state == GATEWAY_LISTENING);

    gw->state = GATEWAY_HOME;
    if (listening == false) {
        next();
        return;
    }
    gw->retry = true;
    gw->retryAt = now + RETRY_MS;
}

static void start(void)
{
    struct gateway *fresh = calloc(1, sizeof(*fresh));

    pthread_mutex_lock(&mutex);
    gw = fresh;
    pthread_mutex_unlock(&mutex);
}

static void stop(void)
{
    struct gateway *old = gw;

    if (gw->state != GATEWAY_HOME) {
        if (relayTx_active())
            rtx_stopTx();
        goHome();
    }
    pthread_mutex_lock(&mutex);
    gw = NULL;
    pthread_mutex_unlock(&mutex);
    free(old);
}

void gateway_init(void)
{
    if (state.settings.gateway == RELAY_ONCE)
        state.settings.gateway = RELAY_OFF;
}

bool gateway_isAway(void)
{
    return away;
}

void gateway_comeBack(void)
{
    if (away == false)
        return;

    if ((gw->state == GATEWAY_SENDING) && relayTx_active()
        && rtx_isTransmitting())
        rtx_stopTx();
    if (restore())
        ui_pushEvent(EVENT_HOST, 0);
}

void gateway_run(const uint32_t now)
{
    if (state.settings.gateway == RELAY_OFF) {
        if (gw != NULL)
            stop();
        return;
    }
    if (gw == NULL)
        start();
    if (gw == NULL)
        return;

    pthread_mutex_lock(&state_mutex);
    const bool isTaken = (gw->state != GATEWAY_HOME) && !away;
    pthread_mutex_unlock(&state_mutex);
    if (isTaken)
        taken(now);

    switch (gw->state) {
        case GATEWAY_HOME:
            atHome(now);
            break;
        case GATEWAY_LISTENING:
            listen(now);
            break;
        default:
            watch(now);
            break;
    }
}

#endif // CONFIG_PARROT
