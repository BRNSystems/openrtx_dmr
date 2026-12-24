/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#ifdef CONFIG_HOSTLINK
#include "core/hostlink.h"
#endif
#include <pthread.h>
#include "core/ui.h"
#include "core/state.h"
#include "core/threads.h"
#include "core/graphics.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/event.h"
#include "rtx/rtx.h"
#include <string.h>
#include "core/utils.h"
#include "core/dcs.h"
#include "core/input.h"
#include "core/backup.h"
#include "core/gps.h"
#include "core/voicePrompts.h"

#if defined(PLATFORM_TTWRPLUS)
#include "pmu.h"
#endif
#ifdef CONFIG_DMR
#include "interfaces/cps_io.h"
#include "interfaces/dmr.h"
#endif

/* Mutex for concurrent access to RTX state variable */
pthread_mutex_t rtx_mutex;
static pthread_t rtx_thread;
static pthread_t ui_thread;

// Configuration sent to the rtx thread. Kept off the UI thread's stack: it
// is large, and the stack also has to hold the deepest drawing path.
static rtxStatus_t rtx_cfg;

#ifdef CONFIG_FORCE_POWER_OFF
#define FORCE_POWER_OFF_HOLD_MS 3000
#endif

#ifdef CONFIG_FLASH_FS
#include "core/log.h"

static pthread_t log_thread;
#endif

#ifdef CONFIG_DMR
/*
 * Talkgroup used when the channel has no valid contact: TG 9, the local
 * talkgroup on most networks.
 */
#define DMR_DEFAULT_TG 9

static uint32_t dmrRxGroup[DMR_RX_GROUP_SIZE];

/**
 * Fill the DMR part of the rtx configuration from the current channel, its
 * contact and the settings.
 */
static void dmrConfigure(rtxStatus_t *cfg)
{
    contact_t contact;
    uint32_t  ownId = state.settings.dmr_id;

    cfg->dmrOwnId     = (ownId <= 0xFFFFFF) ? ownId : 0;
    cfg->dmrColorCode = state.channel.dmr.txColorCode;
    cfg->dmrTimeslot  = (state.channel.dmr.dmr_timeslot == 2) ? 2 : 1;
    cfg->dmrDstId     = DMR_DEFAULT_TG;
    cfg->dmrPrivate   = 0;

    if(cps_readContact(&contact, state.channel.dmr.contact_index) == 0)
    {
        cfg->dmrDstId   = contact.info.dmr.id;
        cfg->dmrPrivate = (contact.info.dmr.contactType == PRIVATE);
    }

    int size = cps_readRxGroup(state.channel.groupList_index, dmrRxGroup,
                               DMR_RX_GROUP_SIZE);
    cfg->dmrRxGroup     = dmrRxGroup;
    cfg->dmrRxGroupSize = (size > 0) ? size : 0;
    cfg->dmrTgFilter    = state.settings.dmr_tgFilter;
    cfg->dmrCcAny       = state.settings.dmr_ccAny;
}
#endif

/**
 * \internal Thread managing user input and UI
 */
void *ui_threadFunc(void *arg)
{
    (void) arg;

    kbd_msg_t   kbd_msg;
    bool        sync_rtx = true;
    long long   time     = 0;
#ifdef CONFIG_FORCE_POWER_OFF
    bool        forceOffHeld = false;
    long long   forceOffStart = 0;
#endif

    // Load initial state and update the UI
    ui_saveState();
    ui_updateGUI();

    // Keep the splash screen for one second  before rendering the new UI screen
    sleepFor(1u, 0u);
    gfx_render();

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        if(input_scanKeyboard(&kbd_msg))
        {
#ifdef CONFIG_FORCE_POWER_OFF
            if (kbd_msg.keys == KEY_ESC) {
                if (!forceOffHeld) {
                    forceOffHeld = true;
                    forceOffStart = time;
                }
            } else {
                forceOffHeld = false;
            }
#endif
            ui_pushEvent(EVENT_KBD, kbd_msg.value);
        }

#ifdef CONFIG_FORCE_POWER_OFF
        if (forceOffHeld && ((time - forceOffStart) >= FORCE_POWER_OFF_HOLD_MS)) {
            platform_forcePowerOff();
            state.devStatus = SHUTDOWN;
            break;
        }
#endif
        pthread_mutex_lock(&state_mutex);   // Lock r/w access to radio state
        ui_updateFSM(&sync_rtx);            // Update UI FSM
        ui_saveState();                     // Save local state copy
        pthread_mutex_unlock(&state_mutex); // Unlock r/w access to radio state
        ui_flushSettings();
    #ifdef CONFIG_SMS_HISTORY
        ui_flushSmsHistory();
    #endif

        vp_tick();                           // continue playing voice prompts in progress if any.

        // If synchronization needed take mutex and update RTX configuration
        if(sync_rtx)
        {
            pthread_mutex_lock(&rtx_mutex);
            rtx_cfg.opMode      = state.channel.mode;
            rtx_cfg.bandwidth   = state.channel.bandwidth;
            rtx_cfg.rxFrequency = state.channel.rx_frequency;
            rtx_cfg.txFrequency = state.channel.tx_frequency;
            rtx_cfg.txPower     = state.channel.power;
#ifdef CONFIG_MASTER_TX_POWER
            rtx_cfg.txPowerLevel = state.settings.masterTxPowerLevel;
            rtx_cfg.txPowerCustom = state.settings.masterTxPowerCustom;
            const uint32_t masterPower =
                tx_power_level_mw(state.settings.masterTxPowerLevel);
            if ((masterPower != 0U) && (masterPower < rtx_cfg.txPower))
                rtx_cfg.txPower = masterPower;
#endif
            rtx_cfg.sqlLevel    = state.settings.sqlLevel;
            rtx_cfg.rxToneEn    = state.channel.fm.rxToneEn;
            rtx_cfg.rxToneType  = state.channel.fm.rxToneType;
            rtx_cfg.rxTone      = dcs_toneValue(state.channel.fm.rxToneType,
                                                state.channel.fm.rxTone);
            rtx_cfg.txToneEn    = state.channel.fm.txToneEn;
            rtx_cfg.txToneType  = state.channel.fm.txToneType;
            rtx_cfg.txTone      = dcs_toneValue(state.channel.fm.txToneType,
                                                state.channel.fm.txTone);
            rtx_cfg.toneEn      = state.tone_enabled;
            rtx_cfg.cwCarrierKeying =
                state.settings.cw_keying != CW_KEYING_AUDIO;
            rtx_cfg.pulsePaHold = state.settings.pulse_pa_hold;
            rtx_cfg.smsTxRequest = state.smsTxRequest;
            state.smsTxRequest = SMS_TX_REQUEST_NONE;

            // Enable Tx if channel allows it and we are in UI main screen
            rtx_cfg.txDisable = state.channel.rx_only || state.txDisable;

            // Copy new M17 CAN, source and destination addresses
            rtx_cfg.can = state.settings.m17_can;
            rtx_cfg.canRxEn = state.settings.m17_can_rx;
            strncpy(rtx_cfg.source_address,      state.settings.callsign, 10);
            strncpy(rtx_cfg.destination_address, state.settings.m17_dest, 10);

            #ifdef CONFIG_DMR
            dmrConfigure(&rtx_cfg);
            #endif

            pthread_mutex_unlock(&rtx_mutex);

            rtx_configure(&rtx_cfg);
            sync_rtx = false;
        }

        // Update UI and render on screen, if necessary
        if(ui_updateGUI() == true)
        {
            gfx_render();
            #ifdef CONFIG_HOSTLINK
            hostlink_screenUpdated();
            #endif
        }

        // 40Hz update rate for keyboard and UI
        time += 25;
        sleepUntil(time);
    }

    ui_terminate();
    gfx_terminate();

    return NULL;
}

/**
 * \internal Thread managing the device and update the global state variable.
 */
void *main_thread(void *arg)
{
    (void) arg;

    long long time = 0;

    #if defined(CONFIG_GPS)
    const struct gpsDevice *gps = platform_initGps();
    if(gps != NULL)
        state.gpsDetected = true;
    #endif

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        #if defined(PLATFORM_TTWRPLUS)
        pmu_handleIRQ();
        #endif

        // Check if power off is requested
        pthread_mutex_lock(&state_mutex);
        if(platform_pwrButtonStatus() == false)
            state.devStatus = SHUTDOWN;
        pthread_mutex_unlock(&state_mutex);

        // Run GPS task
        #if defined(CONFIG_GPS)
        gps_task(gps);
        #endif

        // Run state update task
        state_task();

        // Run this loop once every 5ms
        time += 5;
        sleepUntil(time);
    }

    return NULL;
}

/**
 * \internal Thread for RTX management.
 */
void *rtx_threadFunc(void *arg)
{
    (void) arg;

    rtx_init(&rtx_mutex);

    while(state.devStatus == RUNNING)
    {
        rtx_task();
    }

    rtx_terminate();

    return NULL;
}

#ifdef CONFIG_FLASH_FS
/*
 * Flash writes hold the SPI bus: never while transmitting, and while the
 * squelch is open only as the user allows it (settings_t log_flush_rx).
 * Otherwise a long busy channel holds the lines in RAM, and the ring drops
 * them once full.
 */
static bool logFlushAllowed(void)
{
    if (rtx_isTransmitting())
        return false;

    if (!rtx_rxSquelchOpen())
        return true;

    return log_fill() >= log_rxFlushFill(state.settings.log_flush_rx);
}

/**
 * \internal Thread writing the log to the file system. It sleeps until a
 * line is written, then waits the flush period (settings_t log_period) so
 * that the lines of that period go in one flush, and again for as long as
 * the channel is busy.
 * log_stop() ends it.
 */
static void *log_threadFunc(void *arg)
{
    (void) arg;

    while (log_waitLines()) {
        do {
            sleepFor(0u, log_periodMs(state.settings.log_period));
        } while (!logFlushAllowed());

        log_flush();
    }

    return NULL;
}

static void createLogThread(void)
{
    pthread_attr_t log_attr;
    pthread_attr_init(&log_attr);

    // Not joined: log_stop() flushes and ends it at shutdown
    pthread_attr_setdetachstate(&log_attr, PTHREAD_CREATE_DETACHED);

    #ifndef __ZEPHYR__
    pthread_attr_setstacksize(&log_attr, LOG_THREAD_STKSIZE);
    #else
    void *log_thread_stack = malloc(LOG_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&log_attr, log_thread_stack, LOG_THREAD_STKSIZE);
    #endif

    pthread_create(&log_thread, &log_attr, log_threadFunc, NULL);
}
#endif

/**
 * \internal This function creates all the system tasks and mutexes.
 */
void create_threads()
{
    // Create RTX state mutex
    pthread_mutex_init(&rtx_mutex, NULL);

    // Create rtx radio thread
    pthread_attr_t rtx_attr;
    pthread_attr_init(&rtx_attr);

    #ifndef __ZEPHYR__
    pthread_attr_setstacksize(&rtx_attr, RTX_THREAD_STKSIZE);
    #else
    void *rtx_thread_stack = malloc(RTX_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&rtx_attr, rtx_thread_stack, RTX_THREAD_STKSIZE);
    #endif

    #ifdef _MIOSIX
    // Max priority for RTX thread when running with miosix rtos
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&rtx_attr, &param);
    #endif

    pthread_create(&rtx_thread, &rtx_attr, rtx_threadFunc, NULL);

    // Create UI thread
    pthread_attr_t ui_attr;
    pthread_attr_init(&ui_attr);

    #ifndef __ZEPHYR__
    pthread_attr_setstacksize(&ui_attr, UI_THREAD_STKSIZE);
    #else
    void *ui_thread_stack = malloc(UI_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&ui_attr, ui_thread_stack, UI_THREAD_STKSIZE);
    #endif

    pthread_create(&ui_thread, &ui_attr, ui_threadFunc, NULL);

    #ifdef CONFIG_FLASH_FS
    createLogThread();
    #endif

    #ifdef CONFIG_HOSTLINK
    hostlink_init();
    #endif
}

void join_threads()
{
    pthread_join(ui_thread, NULL);
    pthread_join(rtx_thread, NULL);
}
