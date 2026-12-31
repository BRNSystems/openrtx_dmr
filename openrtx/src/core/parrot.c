/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_PARROT

#include "core/parrot.h"
#include "core/fs.h"
#include "core/net_services.h"
#include "core/recorder.h"
#include "core/relay_tx.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include <stdlib.h>
#include <string.h>

#define SHORTEST_MS 1000    ///< A shorter over is a noise or a key pressed.
#define SAME_MS 400         ///< Overs this near in length are as long.
#define MEMORY_MS 20000     ///< How long a length is kept for.
#define RANDOM_MS 1000      ///< Added to the pause, at most.
#define MAX_AGE_MS 30000    ///< An over waits this long for the channel.
#define ID_PERIOD_MS 600000 ///< Between two identifications.
#define ID_LONGEST_MS 10000 ///< Morse of the longest callsign.

enum parrotState {
    PARROT_LISTENING = 0,
    PARROT_WAITING, ///< An over waits for the channel.
    PARROT_SENDING,
};

/**
 * The parrot, on the heap while it is on.
 */
struct parrot {
    struct parrotMemory memory;
    struct recorderOver over; ///< The one that waits or is sent.
    uint32_t heardAt;         ///< When it had been received.
    uint32_t due;             ///< When it may go out.
    uint32_t idAt;            ///< Last identification.
    freq_t rxFrequency;       ///< Where it was heard.
    uint8_t state;            ///< enum parrotState.
    bool idSent;              ///< idAt holds.
    bool idOwed;              ///< Repeated in FM since then.
};

static struct parrot *parrot;

/*
 * Loops
 */

bool parrot_isEcho(const struct parrotMemory *mem,
                   const struct parrotOver *over)
{
    for (size_t i = 0; i < PARROT_MEMORY; i++) {
        const struct parrotOver *kept = &mem->over[i];
        const uint32_t apart = (kept->ms > over->ms) ? (kept->ms - over->ms) :
                                                       (over->ms - kept->ms);
        const bool sameStation = (over->source != 0)
                              && (over->source == kept->source);

        // From the end of one to the start of the other
        if ((kept->ms != 0) && (apart <= SAME_MS) && !sameStation
            && ((over->at - kept->at) < (MEMORY_MS + over->ms)))
            return true;
    }

    return false;
}

void parrot_remember(struct parrotMemory *mem, const struct parrotOver *over)
{
    mem->over[mem->next] = *over;
    mem->next = (mem->next + 1) % PARROT_MEMORY;
}

/*
 * The station of a call: its DMR ID or its callsign, 0 for none.
 */
static uint32_t sourceOf(const struct recCall *call)
{
    uint32_t hash = 0;

    if (call->srcId != 0)
        return call->srcId;

    for (size_t i = 0; (i < REC_CALLSIGN_SIZE) && (call->callsign[i] != '\0');
         i++)
        hash = (hash * 31) + (uint8_t)call->callsign[i];

    return hash;
}

static bool isOwn(const struct recCall *call)
{
    if (call->srcId != 0)
        return call->srcId == state.settings.dmr_id;

    return (call->callsign[0] != '\0')
        && (strncmp(call->callsign, state.settings.callsign, REC_CALLSIGN_SIZE)
            == 0);
}

/*
 * Whether DMR would send the over to the talkgroup it was for: not inlined,
 * the copy of the status is large.
 */
static bool __attribute__((noinline)) sameTalkgroup(const struct recCall *call)
{
#ifdef CONFIG_DMR
    if (rtx_isDmrMode(call->mode)) {
        const rtxStatus_t status = rtx_getCurrentStatus();
        return (status.dmrCallPrivate == 0)
            && (status.dmrCallId == call->dstId);
    }
#endif
    (void)call;
    return true;
}

/*
 * Whether an over is one to repeat, whoever sent it before.
 */
static bool isWorth(const struct recorderOver *over)
{
    const struct recCall *call = &over->call;
    const uint8_t alone = REC_FLAG_OWN | REC_FLAG_PRIVATE;

    if ((over->ms < SHORTEST_MS) || ((call->flags & alone) != 0)
        || (call->mode != state.channel.mode) || isOwn(call))
        return false;

    // A digital over whose start was missed may be of any station
    return (call->mode == OPMODE_FM) || (sourceOf(call) != 0);
}

/*
 * Work
 */

static uint32_t pauseMs(void)
{
    static const uint16_t pauses[PARROT_PAUSES] = { 500, 1000, 2000, 5000 };

    return pauses[state.settings.parrotPause % PARROT_PAUSES]
         + (netServices_random() % RANDOM_MS);
}

/*
 * Done with the over that waited or was sent.
 */
static void drop(void)
{
    if (parrot->over.temporary)
        fs_remove(parrot->over.path);
    parrot->state = PARROT_LISTENING;
}

static void heard(const struct recorderOver *over, const uint32_t now)
{
    const struct parrotOver mark = {
        .at = now,
        .ms = over->ms,
        .source = sourceOf(&over->call),
    };
    const bool echo = parrot_isEcho(&parrot->memory, &mark);

    if (over->ms >= SHORTEST_MS)
        parrot_remember(&parrot->memory, &mark);

    if (echo) {
        // Another parrot was faster
        const struct parrotOver waiting = {
            .at = parrot->heardAt,
            .ms = parrot->over.ms,
            .source = sourceOf(&parrot->over.call),
        };
        struct parrotMemory only = { .over = { waiting } };
        if ((parrot->state == PARROT_WAITING) && parrot_isEcho(&only, &mark))
            drop();
        return;
    }
    if (!isWorth(over) || (relayTx_allowed() != 0))
        return;

    if (over->temporary)
        recorder_holdOver();
    parrot->over = *over;
    parrot->heardAt = now;
    parrot->due = now + pauseMs();
    parrot->rxFrequency = rtx_getRxFrequency();
    parrot->state = PARROT_WAITING;
}

/*
 * The over that waits goes out, waits on, or is dropped.
 */
static void waitForChannel(const uint32_t now)
{
    const struct recorderOver *over = &parrot->over;
    const bool quiet = relayTx_quiet(now);

    if ((relayTx_allowed() != 0) || (over->call.mode != state.channel.mode)
        || (rtx_getRxFrequency() != parrot->rxFrequency)
        || ((now - parrot->heardAt) >= MAX_AGE_MS)) {
        drop();
        return;
    }
    if (!quiet || ((int32_t)(now - parrot->due) < 0))
        return;

    if (!sameTalkgroup(&over->call) || (relayTx_claim(over->ms, now) != 0)
        || (recorder_send(over->path) != 0)) {
        drop();
        return;
    }
    parrot->state = PARROT_SENDING;
}

static void watchSending(const uint32_t now)
{
    // The file is still read for a moment after the end
    if (relayTx_active() || recorder_sending() || rtx_isTransmitting())
        return;

    const struct parrotOver sent = {
        .at = now,
        .ms = parrot->over.ms,
        .source = sourceOf(&parrot->over.call),
    };
    parrot_remember(&parrot->memory, &sent);
    if (parrot->over.call.mode == OPMODE_FM)
        parrot->idOwed = true;
    drop();
}

/*
 * The callsign in Morse after the first repetition, then every ten minutes
 * in which something was repeated.
 */
static void identify(const uint32_t now)
{
    if (!parrot->idOwed || (state.settings.parrotId == 0)
        || (state.settings.callsign[0] == '\0')
        || (state.channel.mode != OPMODE_FM)
        || (parrot->idSent && ((now - parrot->idAt) < ID_PERIOD_MS)))
        return;

    if (!relayTx_quiet(now) || (relayTx_claim(ID_LONGEST_MS, now) != 0))
        return;

    // A callsign without Morse is not tried again and again
    recorder_sendMorse(state.settings.callsign);
    parrot->idAt = now;
    parrot->idSent = true;
    parrot->idOwed = false;
}

static void stop(void)
{
    recorder_watchOvers(0);
    if (parrot->state == PARROT_SENDING)
        recorder_stop();
    free(parrot);
    parrot = NULL;
}

void parrot_init(void)
{
    if (state.settings.parrot == RELAY_ONCE)
        state.settings.parrot = RELAY_OFF;
}

void parrot_run(const uint32_t now)
{
    if (state.settings.parrot == RELAY_OFF) {
        if (parrot != NULL)
            stop();
        return;
    }
    if (parrot == NULL)
        parrot = calloc(1, sizeof(*parrot));
    if (parrot == NULL)
        return;

    recorder_watchOvers(relayTx_longest());
    if (parrot->state == PARROT_SENDING) {
        watchSending(now);
        return;
    }

    struct recorderOver over;
    if (recorder_takeOver(&over))
        heard(&over, now);
    if (parrot->state == PARROT_WAITING)
        waitForChannel(now);
    else
        identify(now);
}

#endif // CONFIG_PARROT
