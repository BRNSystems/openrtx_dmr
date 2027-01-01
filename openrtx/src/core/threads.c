/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/dmr_call.h"
#include "core/gateway.h"
#include "core/memory_profiling.h"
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
#include "core/trace.h"
#include "core/usb_sound.h"
#include "core/audio_path.h"
#include "core/battery_log.h"
#include "core/fox_history.h"
#include "core/idle_off.h"
#include "core/rx_watch.h"
#include "core/sat_track.h"
#include "core/standby.h"
#include "core/pocsag_rx.h"
#include "core/m17_address.h"
#include "core/ook_presets.h"
#include "interfaces/cps_io.h"
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#ifdef CONFIG_FILE_TRANSFER
#include "core/xfer.h"
#include "interfaces/usb_files.h"
#endif
#endif

#if defined(PLATFORM_TTWRPLUS)
#include "pmu.h"
#endif
#ifdef CONFIG_DMR
#include "interfaces/dmr.h"
#endif

/* Mutex for concurrent access to RTX state variable */
pthread_mutex_t rtx_mutex;
static pthread_t rtx_thread;
static pthread_t ui_thread;

// Configuration sent to the rtx thread. Kept off the UI thread's stack: it
// is large, and the stack also has to hold the deepest drawing path.
static rtxStatus_t rtx_cfg;

#ifdef _MIOSIX
THREAD_MEMORY(rtx_memory, RTX_THREAD_STKSIZE);
THREAD_MEMORY(ui_memory, UI_THREAD_STKSIZE);
#ifdef CONFIG_FLASH_FS
THREAD_MEMORY(log_memory, LOG_THREAD_STKSIZE);
#endif
#endif

#ifdef CONFIG_FORCE_POWER_OFF
#define FORCE_POWER_OFF_HOLD_MS 3000
#endif

// A key was used, or held to light up the dark radio: UI to main thread
static bool radioUsed;

/// Of the boot screen, by enum bootTime, which has two bits.
static const uint8_t bootSeconds[BOOT_TIMES] = { 1, 2, 3, 5 };

/*
 * Steps of the UI thread's loop, marked with trace_step(), so a stall says
 * where it stopped.
 */
enum uiStep
{
    UI_STEP_KEYS = 1,
    UI_STEP_FSM,
    UI_STEP_SETTINGS,
    UI_STEP_FILES,
    UI_STEP_SMS,
    UI_STEP_PROMPTS,
    UI_STEP_RTX,
    UI_STEP_RENDER,
    UI_STEP_SLEEP,
};

#ifdef CONFIG_WATCHDOG
#include "peripherals/watchdog.h"

/*
 * Time the device thread may stop before the watchdog resets the radio:
 * longer than the slowest flash work it does, writing the settings.
 */
#define WATCHDOG_TIMEOUT_MS 16000

/*
 * Time the UI or rtx thread may go without running before the device
 * thread stops kicking the watchdog, so that a hung radio restarts with its
 * trace saying which thread stopped.
 */
#define THREAD_STALL_MS 10000

static const char *const uiStepNames[] =
{
    "?", "keys", "fsm", "settings", "files", "sms", "prompts", "rtx",
    "render", "sleep",
};

/*
 * Trace where a stalled thread stopped: the step of the UI loop.
 */
static void traceStallStep(const enum traceThread thread)
{
    const uint8_t step = trace_lastStep(thread);

    if((thread == TRACE_UI) && (step < ARRAY_SIZE(uiStepNames)))
        trace_event("ui was in %s", uiStepNames[step]);
}

/*
 * Whether the UI or rtx thread has stopped, now. Each stall is traced with
 * the step it stopped in, and so is its end: a thread that comes back
 * before the watchdog fires (a long flash write) lets the kicks resume.
 */
static bool threadStalled(const long long now)
{
    static const enum traceThread watched[] = { TRACE_UI, TRACE_RTX, };
    static const char *const names[] = { "ui", "rtx", };
    static bool stalledThread[ARRAY_SIZE(watched)];
    bool stalled = false;

    if(now < THREAD_STALL_MS)
        return false;

    for(size_t i = 0; i < ARRAY_SIZE(watched); i++)
    {
        /*
         * Signed: a thread may report itself alive after now was read,
         * and its newer time must not wrap into a huge idle time
         */
        const uint32_t last = trace_lastAlive(watched[i]);
        const int32_t idle = (int32_t) ((uint32_t) now - last);
        const bool idleNow = (idle >= THREAD_STALL_MS);

        if(idleNow && !stalledThread[i])
        {
            trace_event("%s stalled, last %lu ms", names[i],
                        (unsigned long) last);
            traceStallStep(watched[i]);
        }
        else if(!idleNow && stalledThread[i])
        {
            trace_event("%s back at %lu ms", names[i], (unsigned long) last);
        }

        stalledThread[i] = idleNow;
        stalled = stalled || idleNow;
    }

    return stalled;
}
#endif

#ifdef CONFIG_FLASH_FS
#include "core/log.h"
#ifdef CONFIG_EVENT_LOG
#include "core/eventlog.h"
#endif

static pthread_t log_thread;
#endif

#ifdef CONFIG_DMR
/*
 * Talkgroup used when the channel has no valid contact: TG 9, the local
 * talkgroup on most networks.
 */
#define DMR_DEFAULT_TG 9

static uint32_t dmrRxGroup[DMR_RX_GROUP_SIZE];

#ifdef CONFIG_TONE_TAIL
/*
 * Tone tail length for the rtx, 0 when off. A length out of range, as an
 * erased settings field, is the default.
 */
static uint16_t toneTailMs(const settings_t *settings)
{
    if (settings->toneTail == TONE_TAIL_OFF)
        return 0;

    if ((settings->toneTailMs < TONE_TAIL_MIN_MS)
        || (settings->toneTailMs > TONE_TAIL_MAX_MS))
        return TONE_TAIL_DEFAULT_MS;

    return settings->toneTailMs;
}

/*
 * Degrees the tail turns a CTCSS tone by, 0 to switch it off.
 */
static uint8_t toneTailTurn(const settings_t *settings)
{
    if (settings->toneTail == TONE_TAIL_180)
        return 180;

    return (settings->toneTail == TONE_TAIL_120) ? 120 : 0;
}
#endif

/**
 * Fill the DMR part of the rtx configuration from a channel, its contact and
 * the settings.
 */
static void dmrConfigure(rtxStatus_t *cfg, const channel_t *ch)
{
    contact_t contact;
    uint32_t  ownId = state.settings.dmr_id;

    cfg->dmrOwnId     = (ownId <= 0xFFFFFF) ? ownId : 0;
    cfg->dmrColorCode = ch->dmr.txColorCode;
    cfg->dmrTimeslot  = dmrCall_slot(ch);
    cfg->dmrDstId     = DMR_DEFAULT_TG;
    cfg->dmrPrivate   = 0;

    // The address of an M17 contact is no DMR ID
    if((cps_readContact(&contact, ch->dmr.contact_index) == 0) &&
       (contact.mode != OPMODE_M17))
    {
        cfg->dmrDstId   = contact.info.dmr.id;
        cfg->dmrPrivate = (contact.info.dmr.contactType == PRIVATE);
    }

    struct dmrCallTarget quick;
    cfg->dmrQuick = dmrCall_getQuick(ch, &quick);
    if(cfg->dmrQuick)
    {
        cfg->dmrDstId   = quick.id;
        cfg->dmrPrivate = quick.privateCall;
    }

    // The DMR modes choose again, other modes show this one
    cfg->dmrCallId      = cfg->dmrDstId;
    cfg->dmrCallPrivate = cfg->dmrPrivate;
    cfg->dmrCallKind    = cfg->dmrQuick ? DMR_TARGET_QUICK : DMR_TARGET_CONTACT;

    int size = cps_readRxGroup(ch->groupList_index, dmrRxGroup,
                               DMR_RX_GROUP_SIZE);
    cfg->dmrRxGroup     = dmrRxGroup;
    cfg->dmrRxGroupSize = (size > 0) ? size : 0;
    cfg->dmrTgFilter    = state.dmrMonitor ? 0 : state.settings.dmr_tgFilter;
    cfg->dmrCcAny       = state.dmrMonitor || state.settings.dmr_ccAny;
    cfg->dmrAnySlot     = state.dmrMonitor;
    cfg->dmrMicGain     = state.settings.dmrMicGain;
    cfg->dmrAliasTx     = state.settings.dmrAliasTx;
    cfg->dmrCheckReply  = state.settings.dmrRadioCheckReply;
    cfg->dmrAlertAck    = state.settings.dmrCallAlertAck;
    cfg->dmrDataAck     = state.settings.dmrDataAck;
    cfg->dmrUdpCompress = state.settings.dmrUdpCompress;
    cfg->dmrEmergencyMode = state.settings.dmrEmergency;
    cfg->dmrCcFinder    = state.settings.dmrCcFinder;
    cfg->dmrReply       = state.settings.dmrReply;
    cfg->dmrPreamble    = state.settings.dmrPreamble;
    cfg->dmrAdmit       = state.settings.dmrAdmit;
    cfg->dmrTones       = state.settings.dmrTones;
}
#endif

#ifdef CONFIG_NXDN
/*
 * Fill the NXDN part of the rtx configuration from a channel, its contact
 * and the settings. The fields of a channel left at 0 are those of the
 * settings.
 */
static void nxdnConfigure(rtxStatus_t *cfg, const channel_t *ch)
{
    const settings_t *s = &state.settings;
    contact_t contact;

    cfg->nxdnRate = s->nxdnRate;
    cfg->nxdnOwnId = s->nxdnId;
    cfg->nxdnDstId = s->nxdnDest;
    cfg->nxdnPrivate = s->nxdnPrivate;
    cfg->nxdnRan = s->nxdnTxRan;
    cfg->nxdnRanWanted = s->nxdnRxRan;
    if (ch->mode != OPMODE_NXDN)
        return;

    if (ch->nxdn.txRan != 0)
        cfg->nxdnRan = ch->nxdn.txRan;
    if (ch->nxdn.rxRan != 0)
        cfg->nxdnRanWanted = ch->nxdn.rxRan;
    if ((ch->nxdn.contact_index != 0)
        && (cps_readContact(&contact, ch->nxdn.contact_index) == 0)
        && (contact.mode != OPMODE_M17)
        && (contact.info.dmr.id >= 1) && (contact.info.dmr.id <= NXDN_ID_MAX))
    {
        cfg->nxdnDstId = contact.info.dmr.id;
        cfg->nxdnPrivate = (contact.info.dmr.contactType == PRIVATE);
    }
}
#endif

#ifdef CONFIG_M17
/*
 * The M17 destination: the one set by the user, else the channel's contact,
 * else broadcast, an empty string. Contact 0 is no contact.
 */
static void m17Destination(const channel_t *ch, char *dst)
{
    contact_t contact;

    memset(dst, 0, M17_ADDRESS_CALL_MAX + 1);
    strncpy(dst, state.settings.m17_dest, M17_ADDRESS_CALL_MAX);
    if ((dst[0] != '\0') || (ch->mode != OPMODE_M17)
        || (ch->m17.contact_index == 0))
        return;

    if ((cps_readContact(&contact, ch->m17.contact_index) == 0)
        && (contact.mode == OPMODE_M17))
        m17addr_decode(contact.info.m17.address, dst);
}
#endif

/**
 * \internal Thread managing user input and UI
 */
void *ui_threadFunc(void *arg)
{
    memprof_registerThread("ui");
    (void) arg;

    kbd_msg_t   kbd_msg;
    bool        sync_rtx = true;
    long long   time     = 0;
    bool        wakeHeld = false;
    long long   wakeStart = 0;
#ifdef CONFIG_FORCE_POWER_OFF
    bool        forceOffHeld = false;
    long long   forceOffStart = 0;
#endif

    // Load initial state and update the UI
    ui_saveState();
    ui_updateGUI();

    // Keep the splash screen for a while before rendering the new UI screen
    sleepFor(bootSeconds[state.settings.bootTime], 0u);
    gfx_render();

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();
        trace_alive(TRACE_UI);
        trace_step(TRACE_UI, UI_STEP_KEYS);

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
            // In standby the keys do nothing, but for waking it up
            if (!state.standby) {
                ui_pushEvent(EVENT_KBD, kbd_msg.value);
                radioUsed = true;
            }
            wakeHeld = state.standby && (kbd_msg.keys == KEY_ENTER);
            wakeStart = time;
        }

        if (wakeHeld && ((time - wakeStart) >= DARK_WAKE_MS)) {
            wakeHeld = false;
            radioUsed = true;
        }

#ifdef CONFIG_FORCE_POWER_OFF
        if (forceOffHeld && ((time - forceOffStart) >= FORCE_POWER_OFF_HOLD_MS)) {
            platform_forcePowerOff();
            state.devStatus = SHUTDOWN;
            break;
        }
#endif
        trace_step(TRACE_UI, UI_STEP_FSM);
        pthread_mutex_lock(&state_mutex);   // Lock r/w access to radio state
        ui_updateFSM(&sync_rtx);            // Update UI FSM
        ui_saveState();                     // Save local state copy
        // Messenger request, also posted by the host link under the mutex
        uint8_t smsTxRequest = SMS_TX_REQUEST_NONE;
        uint8_t smsTag = 0;
        if (sync_rtx) {
            smsTxRequest = state.smsTxRequest;
            state.smsTxRequest = SMS_TX_REQUEST_NONE;
            // Whoever sends without a tag is not followed
            if (smsTxRequest != SMS_TX_REQUEST_NONE) {
                smsTag = state.smsTag;
                state.smsTag = 0;
            }
        }
        pthread_mutex_unlock(&state_mutex); // Unlock r/w access to radio state
        trace_step(TRACE_UI, UI_STEP_SETTINGS);
        ui_flushSettings();
        trace_step(TRACE_UI, UI_STEP_FILES);
    #ifdef CONFIG_FILE_TRANSFER
        // The files are the PC's while USB Files is shown
        #ifdef CONFIG_USB_MTP
        if (!usbFiles_active())
        #endif
            xfer_poll((uint32_t)getTick(), state.settings.fileRx);
    #endif
        trace_step(TRACE_UI, UI_STEP_SMS);
    #ifdef CONFIG_SMS_HISTORY
        ui_flushSmsHistory();
    #endif

        trace_step(TRACE_UI, UI_STEP_PROMPTS);
        vp_tick();                           // continue playing voice prompts in progress if any.

        // If synchronization needed take mutex and update RTX configuration
        trace_step(TRACE_UI, UI_STEP_RTX);
        if(sync_rtx)
        {
#ifdef CONFIG_PARROT
            // The gateway may leave or return while the channel is read
            const bool wasAway = gateway_isAway();
#endif
            // The channel to receive: dual watch may look at the other side
            const channel_t *ch = &state.channel;
#ifdef CONFIG_DUAL_WATCH
            if (state.dualAway)
                ch = state.dualChannel;
#endif

            pthread_mutex_lock(&rtx_mutex);
            rtx_cfg.opMode      = ch->mode;
            if (smsTxRequest != SMS_TX_REQUEST_NONE)
                rtx_cfg.smsTxTag = smsTag;
            rtx_cfg.bandwidth   = ch->bandwidth;
            rtx_cfg.rxFrequency = ch->rx_frequency;
            rtx_cfg.txFrequency = ch->tx_frequency;
            rtx_cfg.txPower     = ch->power;
#ifdef CONFIG_MASTER_TX_POWER
            rtx_cfg.txPowerLevel = state.settings.masterTxPowerLevel;
            rtx_cfg.txPowerCustom = state.settings.masterTxPowerCustom;
            rtx_cfg.txLowTrim = state.settings.txLowTrim;
            const uint32_t masterPower =
                tx_power_level_mw(state.settings.masterTxPowerLevel);
            if ((masterPower != 0U) && (masterPower < rtx_cfg.txPower))
                rtx_cfg.txPower = masterPower;
#endif
            rtx_cfg.sqlLevel    = state.settings.sqlLevel;
            rtx_cfg.sqlHyst     = state.settings.sqlHysteresis;
#ifdef CONFIG_NOISE_SQUELCH
            rtx_cfg.sqlMode     = state.settings.sqlMode;
            rtx_cfg.noiseSql    = state.settings.noiseSql;
#endif
#ifdef CONFIG_RSSI_CAL
            rtx_cfg.sqlDbm        = state.settings.sqlDbm;
            rtx_cfg.rssiOffsetVhf = state.settings.rssiOffsetVhf;
            rtx_cfg.rssiOffsetUhf = state.settings.rssiOffsetUhf;
#endif
            rtx_cfg.rxToneEn    = ch->fm.rxToneEn;
            rtx_cfg.rxToneType  = ch->fm.rxToneType;
            rtx_cfg.rxTone      = dcs_toneValue(ch->fm.rxToneType,
                                                ch->fm.rxTone);
            rtx_cfg.txToneEn    = ch->fm.txToneEn;
            rtx_cfg.txToneType  = ch->fm.txToneType;
            rtx_cfg.txTone      = dcs_toneValue(ch->fm.txToneType,
                                                ch->fm.txTone);
            rtx_cfg.toneEn      = state.tone_enabled;
#ifdef CONFIG_FM_TX_MCU
            rtx_cfg.fmTxMcu     = state.settings.recFmTx;
#endif
#ifdef CONFIG_PACKET_FAST
            rtx_cfg.aprs4800    = state.settings.aprs4800;
#endif
#ifdef CONFIG_TONE_TAIL
            rtx_cfg.toneTailMs     = toneTailMs(&state.settings);
            rtx_cfg.toneTailNoCode = (state.settings.toneTailDcs
                                      == TONE_TAIL_DCS_NO_CODE);
            rtx_cfg.toneTailTurn   = toneTailTurn(&state.settings);
#endif
            rtx_cfg.ledsOff        = (state.settings.blackout
                                      != BLACKOUT_OFF) || state.standby;
#ifdef CONFIG_ROGER_BEEP
            rtx_cfg.rogerBeep      = state.settings.rogerBeep;
#endif
#ifdef CONFIG_TONE_SEARCH
            rtx_cfg.toneSearchKind = state.settings.toneSearchKind;
#endif
#ifdef CONFIG_SELCALL
            memcpy(rtx_cfg.selcallId, state.settings.selcallId,
                   sizeof(rtx_cfg.selcallId));
            rtx_cfg.selcallStd     = state.settings.selcallStd;
            rtx_cfg.selcallWhen    = state.settings.selcallWhen;
            rtx_cfg.selcallRx      = state.settings.selcallRx;
            rtx_cfg.fmDataId       = state.settings.fmDataId;
            memcpy(rtx_cfg.mdcId, state.settings.mdcId,
                   sizeof(rtx_cfg.mdcId));
            rtx_cfg.mdcTx          = state.settings.mdcTx;
            rtx_cfg.mdcDelay       = state.settings.mdcDelay;
#endif
#ifdef CONFIG_FM_MIC_GAIN
            rtx_cfg.fmMicGain     = state.settings.fmMicGain;
#endif
#ifdef CONFIG_FREQ_TRIM
            rtx_cfg.freqTrim      = state.settings.freqTrim;
#endif
#ifdef CONFIG_TX_FREQ_SHIFT
            rtx_cfg.dmrTxShift    = state.settings.dmrTxShift
                                  * TX_SHIFT_UNIT_HZ;
            rtx_cfg.pocsagTxShift = state.settings.pocsagTxShift
                                  * TX_SHIFT_UNIT_HZ;
#endif
            rtx_cfg.pulsePaHold = state.settings.pulse_pa_hold;
#ifdef CONFIG_DEVIATION_SETTINGS
            rtx_cfg.m17DeviationHz = state.settings.m17_deviation_hz;
            rtx_cfg.ysfDeviationHz = state.settings.ysf_deviation_hz;
            rtx_cfg.dmrDeviationHz = state.settings.dmr_deviation_hz;
#endif
#ifdef CONFIG_CHIP_MODEM
#ifdef CONFIG_CHIP_MODEM_ONLY
            rtx_cfg.chipPath = 1;   // No other path for M17 and YSF
#else
            rtx_cfg.chipPath = state.settings.chip_path;
#endif
            rtx_cfg.chipRxInvVhf = state.settings.chip_rx_inv_vhf;
            rtx_cfg.chipRxInvUhf = state.settings.chip_rx_inv_uhf;
            rtx_cfg.chipTxInvert = state.settings.chip_tx_invert;
            rtx_cfg.chipRxGain = state.settings.chip_rx_gain;
            rtx_cfg.chipIdle = state.settings.chip_idle;
            rtx_cfg.chipDibits = state.settings.chip_dibits;
            rtx_cfg.chipTimeout = state.settings.chip_timeout;
#endif

            state_txInhibits(&rtx_cfg, ch);
#ifdef CONFIG_RX_SAVE
            rtx_cfg.rxSave = (state.settings.rxSave == RX_SAVE_ALWAYS)
                          || ((state.settings.rxSave == RX_SAVE_STANDBY)
                              && state.standby);
            rtx_cfg.rxSaveMs = rxWatch_sleepMs(state.settings.rxSaveSleep);
#endif

            // Copy new M17 CAN, source and destination addresses
            rtx_cfg.can = state.settings.m17_can;
            rtx_cfg.canRxEn = state.settings.m17_can_rx;
            strncpy(rtx_cfg.source_address,      state.settings.callsign, 10);
            #ifdef CONFIG_M17
            m17Destination(ch, rtx_cfg.destination_address);
            #ifdef CONFIG_DSTAR
            if (ch->mode == OPMODE_DSTAR)
                strncpy(rtx_cfg.destination_address, state.settings.dstarUr,
                        sizeof(rtx_cfg.destination_address) - 1);
            #endif
            #endif

            #ifdef CONFIG_DMR
            dmrConfigure(&rtx_cfg, ch);
            #endif

            #ifdef CONFIG_NXDN
            nxdnConfigure(&rtx_cfg, ch);
            #endif

            #ifdef CONFIG_M17_BERT
            rtx_cfg.m17BertMode = state.m17BertMode;
            rtx_cfg.m17BertGen  = state.m17BertGen;
            #endif
            #ifdef CONFIG_M17_DEST
            memcpy(rtx_cfg.m17Command, state.m17Command,
                   sizeof(rtx_cfg.m17Command));
            rtx_cfg.m17CommandGen    = state.m17CommandGen;
            rtx_cfg.m17CommandNow    = state.m17CommandNow;
            rtx_cfg.m17CommandLength = state.settings.m17CmdLength;
            #endif
            #ifdef CONFIG_M17_BUSY_WAIT
            rtx_cfg.m17BusyWait = state.settings.m17BusyWait;
            #endif
            #ifdef CONFIG_M17_FAST
            rtx_cfg.m17Speed    = state.settings.m17Speed;
            rtx_cfg.m17Preamble = state.settings.m17Preamble;
            #endif

            #ifdef CONFIG_SATELLITES
            // The Doppler shift of the satellite followed, on this side
            if (ch == &state.channel)
                satTrack_correct(&rtx_cfg.rxFrequency, &rtx_cfg.txFrequency);
            #endif

            #ifdef CONFIG_BAND_SCOPE
            rtx_cfg.scopeStep   = state.settings.scopeStep;
            rtx_cfg.scopeBins   = state.settings.scopeBins;
            rtx_cfg.scopeListen = state.scopeListen;
            rtx_cfg.scopeWrap   = state.settings.scopeWrap;
            rtx_cfg.scopeKeep   = state.settings.scopeKeepFirst;
            rtx_cfg.scopeSettle = state.settings.scopeSettle;
            if(state.scopeActive)
            {
                // Receive only, on the scope's frequency
                rtx_cfg.opMode      = OPMODE_SCOPE;
                rtx_cfg.rxFrequency = state.scopeFreq;
                rtx_cfg.txDisable   = 1;
            }
            #endif

            #ifdef CONFIG_OOK
            struct ookPreset ook;
            if ((rtx_cfg.opMode == OPMODE_OOK) && ookPresets_getActive(&ook)
                && (ook.frequency != 0)) {
                rtx_cfg.rxFrequency = ook.frequency;
                rtx_cfg.txFrequency = ook.frequency;
            }
            #endif

#ifdef CONFIG_PARROT
            rtx_cfg.pttLocked = wasAway || gateway_isAway();
#endif

            pthread_mutex_unlock(&rtx_mutex);

            rtx_configure(&rtx_cfg);
            if (smsTxRequest != SMS_TX_REQUEST_NONE)
                rtx_requestSmsTx(smsTxRequest);
            sync_rtx = false;
        }

        // Update UI and render on screen, if necessary
        trace_step(TRACE_UI, UI_STEP_RENDER);
        if(ui_updateGUI() == true)
        {
            gfx_render();
            #ifdef CONFIG_HOSTLINK
            hostlink_screenUpdated();
            #endif
        }

        // 40Hz update rate for keyboard and UI
        trace_step(TRACE_UI, UI_STEP_SLEEP);
        time += 25;
        sleepUntil(time);
    }

    ui_terminate();
    gfx_terminate();

    // Closes the word file, for the volume to be unmounted
    vp_stop();
    memprof_finishThread();
    return NULL;
}

static void powerDown(void)
{
    pthread_mutex_lock(&state_mutex);
    state.devStatus = SHUTDOWN;
    pthread_mutex_unlock(&state_mutex);
}

#ifdef CONFIG_IDLE_OFF
/*
 * Whether something other than the keys and the PTT uses the radio.
 */
static bool workGoesOn(void)
{
    if ((state.settings.idleOffRx != 0) && rtx_rxSquelchOpen())
        return true;
#ifdef CONFIG_HOSTLINK
    static uint32_t frames;
    const uint32_t heard = hostlink_frames();
    if (heard != frames) {
        frames = heard;
        return true;
    }
#endif
#ifdef CONFIG_VOICE_RECORDER
    struct recorderStatus recorder;
    recorder_getStatus(&recorder);
    if (recorder.state != RECORDER_IDLE)
        return true;
#endif
#if defined(CONFIG_FILE_TRANSFER) && defined(CONFIG_USB_MTP)
    return usbFiles_active();
#else
    return false;
#endif
}

/*
 * Power down a radio nobody uses.
 */
static void watchIdle(struct idleWatch *idle, const bool used,
                      const long long now)
{
    const enum idleStep step =
        idleOff_update(idle, state.settings.idleOff, used || workGoesOn(),
                       platform_getVolumeLevel(), (uint32_t)now);

    state.idleEnds = (step == IDLE_NOTICE);
    if (step == IDLE_POWER_OFF) {
        trace_event("idle: power off");
        powerDown();
    }
}
#endif

/*
 * Follow the power knob: off powers the radio down, or puts it in standby.
 * With the knob on the radio may go dark too.
 */
static void watchKnob(struct standbyWatch *knob, struct darkWatch *dark,
                      struct idleWatch *idle, const long long now)
{
#ifdef CONFIG_STANDBY
    const bool allowed = (state.settings.standby == STANDBY_MODE_ON);
#else
    const bool allowed = false;
#endif
    const enum standbyStep step =
        standby_update(knob, platform_pwrButtonStatus(), allowed, now,
                       standby_limitMs(state.settings.standbyTime));

    if (step != STANDBY_NONE)
        trace_event("knob: step %u, vbat %u mV", step, platform_getVbat());

#ifdef CONFIG_STANDBY
    if (step == STANDBY_NOTICE)
        log_write(LOG_LEVEL_WARN, "standby", "off in %u minutes",
                  STANDBY_NOTICE_MS / 60000U);
    if ((step == STANDBY_POWER_OFF) && knob->active)
        log_write(LOG_LEVEL_WARN, "standby", "over, the radio goes off");
    state.standbyEnds = knob->active && knob->noticed;
#endif

    // Powering down from standby stays silent
    if (step == STANDBY_POWER_OFF) {
        powerDown();
        return;
    }

#ifdef CONFIG_IDLE_OFF
    // With the knob off standby has its own limit
    watchIdle(idle,
              radioUsed || knob->active || (step != STANDBY_NONE)
                  || platform_getPttStatus() || rtx_isTransmitting(),
              now);
#else
    (void)idle;
#endif

#ifdef CONFIG_STANDBY
    const bool sending = !state.standby
                      && (platform_getPttStatus() || rtx_isTransmitting());
    const bool used = radioUsed || sending || (step == STANDBY_LEAVE);
    radioUsed = false;

    const bool isDark =
        standby_dark(dark, state.settings.blackout == BLACKOUT_ALL, used, now);
    const bool standby = knob->active || isDark;
    if (standby == state.standby)
        return;

    trace_event("standby %u", standby);
    pthread_mutex_lock(&state_mutex);
    state.standby = standby;
    pthread_mutex_unlock(&state_mutex);
    audioPath_muteSpeaker(standby);
#else
    (void) dark;
    radioUsed = false;
#endif
}

#if defined(CONFIG_FOX_HISTORY) || defined(CONFIG_BATTERY_LOG)
/*
 * UTC, seconds since 2000, or 0: a clock before 2025 was never set.
 */
static uint32_t clockSeconds(void)
{
    return (state.time.year < 25) ? 0 : datetime_toSeconds(&state.time);
}
#endif

#ifdef CONFIG_FOX_HISTORY
/*
 * Log a fox hunt, not while transmitting: there is no level to measure.
 */
static void logFoxhunt(const uint32_t now)
{
    struct foxReading reading = {
        .time = clockSeconds(),
        .frequency = state.channel.rx_frequency,
        .level = state.rssi,
#ifdef CONFIG_GPS
        .gps = state.settings.gps_enabled ? &state.gps_data : NULL,
#endif
    };

    if (rtx_isTransmitting())
        return;

    foxLog_update(state.foxActive && state.settings.foxLog, &reading, now);
}
#endif

#ifdef CONFIG_BATTERY_LOG
/*
 * Keep the history of the battery. The state is written by this thread.
 */
static void followBattery(const uint32_t now)
{
    batteryLog_update(state.v_bat, state.charge, now, clockSeconds(),
                      state.settings.batteryLog,
                      !rtx_rxSquelchOpen() && !rtx_isTransmitting());
}
#endif

/**
 * \internal Thread managing the device and update the global state variable.
 */
void *main_thread(void *arg)
{
    memprof_registerThread("main");
    (void) arg;

    long long time = 0;
    long long lastBeat = 0;
    struct standbyWatch knob = { 0 };
    struct darkWatch dark = { .since = (uint32_t) getTick() };
    struct idleWatch idle = { .since = (uint32_t) getTick() };

    #ifdef CONFIG_WATCHDOG
    watchdog_start(WATCHDOG_TIMEOUT_MS);
    #endif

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

        trace_alive(TRACE_MAIN);
        #ifdef CONFIG_WATCHDOG
        if(threadStalled(time) == false)
            watchdog_kick();
        #endif

        watchKnob(&knob, &dark, &idle, time);

        // Heartbeat of the trace, once a second
        if((time - lastBeat) >= 1000)
        {
            lastBeat = time;
            trace_beat(platform_getVbat(), (uint32_t) getCurrentFreeHeap());
        }

        // Run GPS task
        #if defined(CONFIG_GPS)
        gps_task(gps);
        #endif

        // Run state update task
        state_task();

        #ifdef CONFIG_FOX_HISTORY
        logFoxhunt((uint32_t) time);
        #endif

        #ifdef CONFIG_BATTERY_LOG
        followBattery((uint32_t) time);
        #endif

        #if defined(CONFIG_POCSAG) && defined(CONFIG_DATA_RX) \
            && defined(CONFIG_FLASH_FS)
        // Received pages to their file, not while a flash erase would
        // stall the CPU under a signal
        if(state.settings.pocsagSave && !rtx_rxSquelchOpen()
           && !rtx_isTransmitting())
            pocsagRx_savePages();
        #endif

        #ifdef CONFIG_USB_SOUND
        usbSound_refresh();
        usbSound_task();
        #endif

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
    memprof_registerThread("rtx");
    (void) arg;

    rtx_init(&rtx_mutex);

    while(state.devStatus == RUNNING)
    {
        trace_alive(TRACE_RTX);
        rtx_task();
    }

    rtx_terminate();

    memprof_finishThread();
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
 * line or an event log record is written, then waits the flush period
 * (settings_t log_period) so that the lines of that period go in one flush,
 * and again for as long as the channel is busy.
 * log_stop() ends it.
 */
static void *log_threadFunc(void *arg)
{
    (void) arg;

    memprof_registerThread("log");

    while (log_waitLines()) {
        do {
            sleepFor(0u, log_periodMs(state.settings.log_period));
        } while (!logFlushAllowed());

        log_flush();
#ifdef CONFIG_EVENT_LOG
        eventlog_flush();
#endif
    }

    memprof_finishThread();
    return NULL;
}

static void createLogThread(void)
{
    pthread_attr_t log_attr;
    pthread_attr_init(&log_attr);

    // Not joined: log_stop() flushes and ends it at shutdown
    pthread_attr_setdetachstate(&log_attr, PTHREAD_CREATE_DETACHED);

    #if defined(_MIOSIX)
    pthread_attr_setstack(&log_attr, log_memory, sizeof(log_memory));
    #elif !defined(__ZEPHYR__)
    pthread_attr_setstacksize(&log_attr, LOG_THREAD_STKSIZE);
    #else
    void *log_thread_stack = malloc(LOG_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&log_attr, log_thread_stack, LOG_THREAD_STKSIZE);
    #endif

    if(pthread_create(&log_thread, &log_attr, log_threadFunc, NULL) != 0)
        trace_event("log thread not started");
}
#endif

/**
 * \internal This function creates all the system tasks and mutexes.
 */
void create_threads()
{
    // Create RTX state mutex
    pthread_mutex_init(&rtx_mutex, NULL);

    #ifdef CONFIG_VOICE_RECORDER
    // Before the rtx thread, which hands it frames; off if it fails
    recorder_init();
    #endif

    // Create rtx radio thread
    pthread_attr_t rtx_attr;
    pthread_attr_init(&rtx_attr);

    #if defined(_MIOSIX)
    pthread_attr_setstack(&rtx_attr, rtx_memory, sizeof(rtx_memory));
    #elif !defined(__ZEPHYR__)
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

    if(pthread_create(&rtx_thread, &rtx_attr, rtx_threadFunc, NULL) != 0)
        trace_event("rtx thread not started");

    // Create UI thread
    pthread_attr_t ui_attr;
    pthread_attr_init(&ui_attr);

    #if defined(_MIOSIX)
    pthread_attr_setstack(&ui_attr, ui_memory, sizeof(ui_memory));
    #elif !defined(__ZEPHYR__)
    pthread_attr_setstacksize(&ui_attr, UI_THREAD_STKSIZE);
    #else
    void *ui_thread_stack = malloc(UI_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&ui_attr, ui_thread_stack, UI_THREAD_STKSIZE);
    #endif

    if(pthread_create(&ui_thread, &ui_attr, ui_threadFunc, NULL) != 0)
        trace_event("ui thread not started");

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
