/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/audio/C6000_symtx.h"
#include "drivers/audio/C6000_slots.hpp"
#include "drivers/audio/stm32_pwm.h"
#include "interfaces/delays.h"
#include "peripherals/gpio.h"
#include "hwconfig.h"
#include <pthread.h>
#include <errno.h>

/*
 * Symbol rates: 4800/s is the chip's slot rate (RF 10.3). 2400/s has no
 * set-up of its own: a 4800/s stream with each symbol twice (RF 10.1,
 * docs/hardware-facts.md section 4a), still refused here.
 */
static constexpr uint32_t SYMBOL_RATE = 4800;
static constexpr uint32_t SYMBOL_RATE_HALF = 2400;

static C6000Slots slots;
static struct streamCtx *symCtx; ///< Stream sent through the chip, if any.
static struct streamCtx *stream; ///< Stream of the running session.
static size_t readPos;           ///< Next symbol to send.
static uint8_t idleHalf;         ///< Half last given out by symtx_data().
static bool filled[2];           ///< Half refilled since it was last sent.
static bool active;              ///< Session running, task serving it.
static bool stopReq;             ///< Stop at the next sync point.
static bool dataEnd;             ///< No more data after the stop.
static bool aborted;             ///< Terminated: PA off, end at once.
static bool syncPoint;
static bool paKeyed;             ///< Last state given to paControl.
static uint32_t sessions;        ///< Sessions ended.
static uint32_t slotsSent;       ///< Data slots sent.
static uint32_t underruns;       ///< Idle slots for lack of data.
static uint32_t timeouts;        ///< Sessions ended by the timeout.
static uint8_t dibitMap;         ///< enum chipDibits.
static uint8_t idlePattern;      ///< enum chipIdle.
static void (*paControl)(const bool on);
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wakeup = PTHREAD_COND_INITIALIZER;

static bool isSymbolRate(const uint32_t rate)
{
    return (rate == SYMBOL_RATE) || (rate == SYMBOL_RATE_HALF);
}

/*
 * Timeslot interrupt events, PC0 on EXTI line 0: the line is unmasked in
 * EXTI_IMR, so its pending bit is set on each falling edge, and EXTI0 stays
 * off in the NVIC, so no handler runs and the task polls the bit (RM0090,
 * "Interrupts and events", EXTI functional description). Same line set-up
 * as dmr_UV3x0.cpp, which owns the handler.
 */
static void eventsOn()
{
    gpio_setMode(DMR_TS_INT, INPUT);

    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    __DSB();

    SYSCFG->EXTICR[0] = (SYSCFG->EXTICR[0] & ~SYSCFG_EXTICR1_EXTI0)
                      | SYSCFG_EXTICR1_EXTI0_PC;
    EXTI->RTSR &= ~EXTI_RTSR_TR0;
    EXTI->FTSR |= EXTI_FTSR_TR0;
    EXTI->PR = EXTI_PR_PR0;
    EXTI->IMR |= EXTI_IMR_MR0;
}

static void eventsOff()
{
    EXTI->IMR &= ~EXTI_IMR_MR0;
    EXTI->PR = EXTI_PR_PR0;
    NVIC_ClearPendingIRQ(EXTI0_IRQn);
}

/*
 * Tell the radio driver when the PA may be on. Called with the mutex held.
 */
static void keyPa(const bool on)
{
    if (on == paKeyed)
        return;

    paKeyed = on;
    paControl(on);
}

/*
 * The PA goes off before the chip leaves physical layer mode. After a
 * terminate the stream was already released, and its context may serve
 * another stream by now: it is left alone.
 */
static void endSession()
{
    pthread_mutex_lock(&mutex);
    keyPa(false);
    pthread_mutex_unlock(&mutex);

    C6000.stopSymbolTx();
    eventsOff();

    pthread_mutex_lock(&mutex);
    active = false;
    sessions++;
    underruns += slots.underruns();
    if (aborted == false) {
        stream->running = 0;
        syncPoint = true;
        pthread_cond_signal(&wakeup);
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * One slot of symbols sent: move on, and wake the producer at the middle
 * and at the end of the buffer. Called with the mutex held.
 */
static void advance()
{
    size_t half = stream->bufSize / 2;
    size_t prev = readPos;
    bool isSyncPoint = false;

    readPos += C6000Slots::SLOT_SYMBOLS;

    if ((prev < half) && (readPos >= half)) {
        filled[0] = false;
        isSyncPoint = true;
    }

    if (readPos >= stream->bufSize) {
        readPos = 0;
        filled[1] = false;
        isSyncPoint = true;
    }

    if (isSyncPoint == false)
        return;

    if (stopReq) {
        dataEnd = true;
        slots.stop();
    }

    syncPoint = true;
    pthread_cond_signal(&wakeup);
}

void C6000symtx_task()
{
    if (active == false)
        return;

    uint32_t now = getTick();

    if ((EXTI->PR & EXTI_PR_PR0) == 0) {
        if (slots.expire(now)) {
            timeouts++;
            endSession();
        }

        return;
    }

    EXTI->PR = EXTI_PR_PR0;

    pthread_mutex_lock(&mutex);
    bool ready = false;
    if (aborted) {
        slots.abort();
    } else {
        uint8_t current = (readPos < (stream->bufSize / 2)) ? 0 : 1;
        ready = filled[current] && (dataEnd == false);
        if (stopReq && (ready == false) && (dataEnd == false)) {
            dataEnd = true;
            slots.stop();
        }
    }
    C6000Slots::Fill fill = slots.interrupt(now, ready);
    keyPa(slots.paAllowed() && (aborted == false));

    uint8_t symbols[HR_C6000::SYMBOL_HALF_BYTES];
    if (fill == C6000Slots::Fill::DATA) {
        C6000Slots::pack(&stream->buffer[readPos], C6000Slots::SLOT_SYMBOLS,
                         symbols, dibitMap, idlePattern);
        slotsSent++;
        advance();
    }
    pthread_mutex_unlock(&mutex);

    switch (fill) {
    case C6000Slots::Fill::NONE:
        endSession();
        break;
    case C6000Slots::Fill::IDLE:
        C6000Slots::packIdle(symbols, sizeof(symbols), dibitMap, idlePattern);
        C6000.writeSymbols(slots.half(), symbols);
        break;
    case C6000Slots::Fill::DATA:
        C6000.writeSymbols(slots.half(), symbols);
        break;
    }
}

void C6000symtx_stats(struct chipModemStats *stats)
{
    pthread_mutex_lock(&mutex);
    stats->txSessions = sessions;
    stats->txSlots = slotsSent;
    stats->txUnderruns = underruns + (active ? slots.underruns() : 0);
    stats->txTimeouts = timeouts;
    stats->txActive = active ? 1 : 0;
    stats->paOn = paKeyed ? 1 : 0;
    pthread_mutex_unlock(&mutex);
}

void C6000symtx_setPaControl(void (*paKey)(const bool on))
{
    paControl = paKey;
}

void C6000symtx_setFormat(const uint8_t map, const uint8_t idle)
{
    pthread_mutex_lock(&mutex);
    dibitMap = map;
    idlePattern = idle;
    pthread_mutex_unlock(&mutex);
}

void C6000symtx_setTimeout(const uint32_t ms)
{
    pthread_mutex_lock(&mutex);
    slots.setTimeout(ms);
    pthread_mutex_unlock(&mutex);
}

static int symtx_start(struct streamCtx *ctx)
{
    if ((ctx->running != 0) || active)
        return -EBUSY;

    if (ctx->bufMode != BUF_CIRC_DOUBLE)
        return -EINVAL;

    if ((ctx->bufSize == 0)
        || ((ctx->bufSize % (2 * C6000Slots::SLOT_SYMBOLS)) != 0))
        return -EINVAL;

    if (ctx->sampleRate != SYMBOL_RATE)
        return -ENOTSUP;

    // Line 0 unmasked: the DMR driver runs and owns it
    if ((EXTI->IMR & EXTI_IMR_MR0) != 0)
        return -EBUSY;

    uint8_t idle[HR_C6000::SYMBOL_HALF_BYTES];
    C6000Slots::packIdle(idle, sizeof(idle), dibitMap, idlePattern);

    C6000.startSymbolTx(idle);

    stream = ctx;
    readPos = 0;
    idleHalf = 1;
    filled[0] = true;
    filled[1] = true;
    stopReq = false;
    dataEnd = false;
    aborted = false;
    syncPoint = false;
    slots.reset(getTick());
    ctx->running = 1;

    eventsOn();
    active = true;

    return 0;
}

static int symtx_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    size_t half = ctx->bufSize / 2;

    // While the first half is sent, the second is free, and the reverse
    pthread_mutex_lock(&mutex);
    idleHalf = (readPos < half) ? 1 : 0;
    pthread_mutex_unlock(&mutex);

    *buf = ctx->buffer + (idleHalf * half);
    return half;
}

static int symtx_sync(struct streamCtx *ctx, uint8_t dirty)
{
    if (ctx->running == 0)
        return -1;

    pthread_mutex_lock(&mutex);

    // After a stop: wait for the last symbol and the idle slot to be sent
    if (stopReq) {
        while (active && (aborted == false))
            pthread_cond_wait(&wakeup, &mutex);

        syncPoint = false;
        pthread_mutex_unlock(&mutex);
        return 0;
    }

    if (dirty != 0)
        filled[idleHalf] = true;

    // Overrun: a sync point passed while the caller was filling
    if (syncPoint) {
        syncPoint = false;
        pthread_mutex_unlock(&mutex);
        return -1;
    }

    while (syncPoint == false)
        pthread_cond_wait(&wakeup, &mutex);

    syncPoint = false;
    pthread_mutex_unlock(&mutex);

    // Woken by the end of the session
    if (ctx->running == 0)
        return -1;

    return 0;
}

static void symtx_stop(struct streamCtx *ctx)
{
    (void)ctx;

    pthread_mutex_lock(&mutex);
    stopReq = true;
    pthread_mutex_unlock(&mutex);
}

/*
 * Immediate stop: the stream is released and the PA keyed off now; the chip leaves physical layer mode at the next interrupt or,
 * without one, at the interrupt timeout. Until then a new symbol stream is
 * refused.
 */
static void symtx_terminate(struct streamCtx *ctx)
{
    pthread_mutex_lock(&mutex);
    if (active && (ctx == stream) && (aborted == false)) {
        keyPa(false);
        aborted = true;
        ctx->running = 0;
        syncPoint = true;
        pthread_cond_signal(&wakeup);
    }
    pthread_mutex_unlock(&mutex);
}

static int router_start(const uint8_t instance, const void *config,
                        struct streamCtx *ctx)
{
    if (isSymbolRate(ctx->sampleRate) == false) {
        // A stream slot once used for symbols, now reused for audio
        if (ctx == symCtx)
            symCtx = NULL;

        return stm32_pwm_audio_driver.start(instance, config, ctx);
    }

    int ret = symtx_start(ctx);
    if (ret == 0)
        symCtx = ctx;

    return ret;
}

static int router_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    if (ctx != symCtx)
        return stm32_pwm_audio_driver.data(ctx, buf);

    return symtx_data(ctx, buf);
}

static int router_sync(struct streamCtx *ctx, uint8_t dirty)
{
    if (ctx != symCtx)
        return stm32_pwm_audio_driver.sync(ctx, dirty);

    return symtx_sync(ctx, dirty);
}

static void router_stop(struct streamCtx *ctx)
{
    if (ctx != symCtx) {
        stm32_pwm_audio_driver.stop(ctx);
        return;
    }

    symtx_stop(ctx);
}

static void router_terminate(struct streamCtx *ctx)
{
    if (ctx != symCtx) {
        stm32_pwm_audio_driver.terminate(ctx);
        return;
    }

    symtx_terminate(ctx);
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
const struct audioDriver C6000_symtx_audio_driver = {
    .start = router_start,
    .data = router_data,
    .sync = router_sync,
    .stop = router_stop,
    .terminate = router_terminate,
};
#pragma GCC diagnostic pop
