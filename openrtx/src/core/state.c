/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/converter.h"
#include "core/gateway.h"
#include "core/mic_vox.h"
#include "core/usb_sound.h"
#include "core/ui.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "core/event.h"
#include "core/state.h"
#include "protocols/data/sms_history.h"
#include "core/battery.h"
#include "hwconfig.h"
#include "interfaces/platform.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include "core/crc.h"
#include "core/trace.h"
#include "core/cps.h"
#include "core/rssi.h"
#include "core/scan.h"
#include "core/dualwatch.h"
#include "core/sstv_save.h"
#include "protocols/data/sstv.h"
#include "rtx/rtx.h"
#include <errno.h>
#ifdef CONFIG_SETTINGS_FILE
#include "core/fs.h"
#include "core/settings_file.h"
#endif
#ifdef CONFIG_SETTINGS_INI
#include <stdlib.h>
#include "core/config_file.h"
#include "core/file_job.h"
#include "core/ui.h"
#endif

// Settings and VFO are saved once a change has been stable this long
#define SETTINGS_SAVE_DELAY_MS 2000
#define SETTINGS_CHECK_PERIOD_MS 500
#define SETTINGS_SLOW_SAVE_MS 1000 ///< A UI stall this long is traced.
#define SETTINGS_RETRY_MS 10000    ///< After a save that failed.
#define SETTINGS_HOLD_MS 3000      ///< Longest wait for the PC's reload.

#ifdef ENABLE_STDIO
#include <stdio.h>

// Results of the boot-time load, printed once USB is up
static int bootSettingsRet;
static int bootVfoRet;
#endif

#ifdef CONFIG_SAFE_START
static struct safeStartHold hold; ///< Of the power-on.
#endif

state_t state;
pthread_mutex_t state_mutex;
static long long int lastUpdate = 0;
// CRC of the settings and VFO last stored
static uint16_t savedCrc;
/**
 * The last save that failed, not repeated at once: each one wears the flash.
 */
static struct {
    long long at; ///< When.
    int ret;      ///< Its error, 0: the last one succeeded.
    uint16_t crc; ///< CRC of what it was to store.
} failed;
#ifdef CONFIG_SETTINGS_INI
/*
 * Stack of the saving thread: its deepest path, the rename that compacts a
 * directory, is 2120 B of Cortex-M4 frames (scripts/stack_depth.py, with the
 * calls by pointer into the flash driver).
 */
#define SAVE_STACK_SIZE 3072U

/**
 * What the saving thread writes, and what came of it.
 */
struct saveCopy {
    settings_t settings;
    channel_t vfo;
    uint16_t crc; ///< As settingsCrc() had it.
    int ret;      ///< Result, once the thread ended.
};

static struct fileJob saveJob;
static struct saveCopy *saving; ///< On the heap while saveJob is active.
// Held while settings.ini is written or read, before state_mutex
static pthread_mutex_t fileMutex = PTHREAD_MUTEX_INITIALIZER;
static bool held;         ///< The file is the PC's: no save.
static uint32_t heldAt;   ///< Since when.
static bool storedHere;   ///< savedCrc is of a file this firmware wrote.
static uint32_t storedFs; ///< fs_generation() after that.
#endif
#ifdef CONFIG_SETTINGS_FILE
// Settings taken from the sector or the defaults with a volume mounted
static bool fileBehind;
#endif

// Commonly used frequency steps, expressed in Hz
const uint32_t freq_steps[] = { 1000,  5000,  6250,  10000, 12500,
                                15000, 20000, 25000, 50000, 100000 };
const size_t n_freq_steps = sizeof(freq_steps) / sizeof(freq_steps[0]);

/*
 * A deviation from NVM, or its default when out of range.
 */
static uint16_t checkDeviation(const uint16_t hz, const uint16_t defaultHz)
{
    if ((hz < DEVIATION_MIN_HZ) || (hz > DEVIATION_MAX_HZ))
        return defaultHz;

    return hz;
}

/*
 * Replace the tuning settings a loaded block does not hold, as an erased
 * field, by their defaults.
 */
static void checkTuningSettings(settings_t *s)
{
    const int8_t gain = s->fmMicGain;

    if ((gain < FM_MIC_GAIN_MIN) || (gain > FM_MIC_GAIN_MAX)
        || (((gain - FM_MIC_GAIN_MIN) % FM_MIC_GAIN_STEP) != 0))
        s->fmMicGain = default_settings.fmMicGain;
    if (s->dmrMicGain > DMR_MIC_GAIN_MAX)
        s->dmrMicGain = default_settings.dmrMicGain;
    if ((s->dmrTxShift < -DMR_TX_SHIFT_MAX)
        || (s->dmrTxShift > DMR_TX_SHIFT_MAX))
        s->dmrTxShift = default_settings.dmrTxShift;
    if ((s->pocsagTxShift < -POCSAG_TX_SHIFT_MAX)
        || (s->pocsagTxShift > POCSAG_TX_SHIFT_MAX))
        s->pocsagTxShift = default_settings.pocsagTxShift;
    if ((s->ysfPreamble < YSF_PREAMBLE_MIN)
        || (s->ysfPreamble > YSF_PREAMBLE_MAX))
        s->ysfPreamble = default_settings.ysfPreamble;
    if ((s->usbVoxHang == 0) || (s->usbVoxHang > USB_SOUND_VOX_HANG_MAX))
        s->usbVoxHang = default_settings.usbVoxHang;
    if (s->voxLevel > MIC_VOX_LEVELS)
        s->voxLevel = default_settings.voxLevel;
}

/*
 * Replace SSTV settings out of range, as an erased field, by their
 * defaults.
 */
static void checkSstvSettings(settings_t *s)
{
    if (s->sstv_save >= SSTV_SAVE_MODES)
        s->sstv_save = default_settings.sstv_save;
    if (s->sstv_keep >= SSTV_SAVE_KEEPS)
        s->sstv_keep = default_settings.sstv_keep;
    if (settings_sstvTxMode(s) >= SSTV_MODES)
        settings_setSstvTxMode(s, settings_sstvTxMode(&default_settings));
}

/*
 * Replace the settings of the APRS beacons out of range, as erased fields, by
 * their defaults, which transmit nothing.
 */
static void checkAprsSettings(settings_t *s)
{
    if (s->aprsSmart >= APRS_SMART_NUM) {
        s->aprsSmart = default_settings.aprsSmart;
        s->aprsFrequency = default_settings.aprsFrequency;
        s->aprsSsid = default_settings.aprsSsid;
        s->aprsPower = default_settings.aprsPower;
        memcpy(s->aprsSymbol, default_settings.aprsSymbol,
               sizeof(s->aprsSymbol));
        memcpy(s->aprsComment, default_settings.aprsComment,
               sizeof(s->aprsComment));
    }
    s->aprsSymbol[sizeof(s->aprsSymbol) - 1] = '\0';
    s->aprsComment[sizeof(s->aprsComment) - 1] = '\0';
}

/*
 * Follow the safe power-on, core/safe_start.h.
 */
static void updateHold(void)
{
#ifdef CONFIG_SAFE_START
    state.holdLeft = safeStart_left(&hold, &state.settings, (uint32_t)getTick(),
                                    platform_getPttStatus());
#endif
}

void state_init()
{
    pthread_mutex_init(&state_mutex, NULL);

#ifdef CONFIG_SMS_HISTORY
    sms_history_default_init();
#endif

    int settingsRet = -ENOENT;
    int vfoRet = -ENOENT;

#ifdef CONFIG_SETTINGS_FILE
    // Fields a shorter file does not hold keep their defaults
    state.settings = default_settings;
    state.channel = cps_getDefaultChannel();
#ifdef CONFIG_SETTINGS_INI
    // The text file first; without one, the binary file, then saved as text
    settingsRet = configFile_load(&state.settings, &state.channel, NULL);
    const bool textBehind = (settingsRet < 0) && fs_isMounted();
    if (settingsRet < 0)
        settingsRet = settingsFile_load(&state.settings, &state.channel);
#else
    settingsRet = settingsFile_load(&state.settings, &state.channel);
    const bool textBehind = false;
#endif
    vfoRet = settingsRet;
    fileBehind = ((settingsRet < 0) && fs_isMounted()) || textBehind;
#endif

    /*
     * Try loading settings from nonvolatile memory and default to sane values
     * in case of failure. With a settings file, the sector is read once, to
     * move its content into the file.
     */
    if (settingsRet < 0) {
        settingsRet = nvm_readSettings(&state.settings);
        if (settingsRet < 0)
            state.settings = default_settings;
    }

    checkTuningSettings(&state.settings);
    checkSstvSettings(&state.settings);
    checkAprsSettings(&state.settings);

#ifdef CONFIG_RSSI_CAL
    // A block saved before the dBm squelch existed
    rssi_checkSettings(&state.settings.sqlDbm, state.settings.sqlLevel,
                       &state.settings.rssiOffsetVhf,
                       &state.settings.rssiOffsetUhf);
#endif

#ifdef CONFIG_SCAN
    // A block saved before the scan settings existed
    scan_checkSettings(&state.settings);
#endif

    /*
     * Try loading VFO configuration from nonvolatile memory and default to sane
     * values in case of failure.
     */
    if (vfoRet < 0) {
        vfoRet = nvm_readVfoChannelData(&state.channel);
        if (vfoRet < 0)
            state.channel = cps_getDefaultChannel();
    }

    cps_checkTones(&state.channel);

#ifdef CONFIG_DUAL_WATCH
    // A block saved before dual watch existed; side B starts on its VFO
    dualwatch_checkSettings(&state.settings);
    memset(&state.dualOther, 0x00, sizeof(state.dualOther));
    state.dualOther.channel = state.settings.dualVfoB;
    state.dualOther.vfo = state.settings.dualVfoB;
    state.dualSideB = 0;
    state.dualAway = 0;
    state.dualChannel = &state.dualOther.channel;
    state.dualListed = 0;
    state.dualRequest = DUAL_REQUEST_NONE;
#endif

#ifdef ENABLE_STDIO
    bootSettingsRet = settingsRet;
    bootVfoRet = vfoRet;
#endif

/*
     * Initialise remaining fields
     */
#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
#endif
    state.v_bat = battery_trim(platform_getVbat(), state.settings.vbatTrim);
    state.charge = battery_getCharge(state.v_bat);
    state.rssi = -127.0f;
#ifdef CONFIG_SAFE_START
    hold.since = (uint32_t)getTick();
#endif
    updateHold();
    const uint8_t knob = platform_getVolumeLevel();
    state.volume = state_volume(knob, knob);

    state.channel_index = 0; // Set default channel index (it is 0-based)
    state.bank_enabled = false;
    state.rtxStatus = RTX_OFF;
    state.emergency = false;
    state.txDisable = false;
    state.uiTxDisable = false;
    state.pttInMenus = 0;
    state.ownInMenus = 0;
    state.step_index = 4; // Default frequency step 12.5kHz

    // Force brightness field to be in range 0 - 100
    if (state.settings.brightness > 100) {
        state.settings.brightness = 100;
    }

    // Fields added after a stored block read as whatever followed it
    state.settings.m17_deviation_hz =
        checkDeviation(state.settings.m17_deviation_hz, DEVIATION_M17_HZ);
    state.settings.ysf_deviation_hz =
        checkDeviation(state.settings.ysf_deviation_hz, DEVIATION_YSF_HZ);
    state.settings.dmr_deviation_hz =
        checkDeviation(state.settings.dmr_deviation_hz, DEVIATION_DMR_HZ);
    if (state.settings.chip_rx_gain == 0)
        state.settings.chip_rx_gain = CHIP_RX_GAIN_DEFAULT;
}

static uint16_t settingsCrc(const channel_t *vfo)
{
    return crc_ccitt(&state.settings, sizeof(state.settings))
         ^ crc_ccitt(vfo, sizeof(*vfo));
}

/*
 * Save to the settings file while a volume is mounted, else to the NVM.
 */
static int writeSettings(const settings_t *settings, const channel_t *vfo,
                         bool (*stop)(void))
{
#if defined(CONFIG_SETTINGS_INI)
    pthread_mutex_lock(&fileMutex);
    const int ret = configFile_save(settings, vfo, stop);
    if (ret == 0)
        storedFs = fs_generation();
    pthread_mutex_unlock(&fileMutex);
    if (ret != -ENODEV)
        return ret;
#elif defined(CONFIG_SETTINGS_FILE)
    (void)stop;
    const int ret = settingsFile_save(settings, vfo);
    if (ret != -ENODEV)
        return ret;
#else
    (void)stop;
#endif

    return nvm_writeSettingsAndVfo(settings, vfo);
}

/*
 * A save of what had this CRC ended.
 */
static void noteSave(const uint16_t crc, const int ret)
{
    // Given up for a transmission or the PC: not a failure
    if (ret == -ECANCELED)
        return;

    failed.ret = ret;
    if (ret < 0) {
        failed.crc = crc;
        failed.at = getTick();
        trace_event("settings not saved: %d", ret);
        return;
    }

    savedCrc = crc;
#ifdef CONFIG_SETTINGS_INI
    storedHere = true;
#endif
}

/*
 * Whether what has this CRC could not be saved just before.
 */
static bool failedBefore(const uint16_t crc)
{
    return (failed.ret < 0) && (failed.crc == crc)
        && ((getTick() - failed.at) < SETTINGS_RETRY_MS);
}

/*
 * Store the settings and the VFO whose CRC is crc, before returning.
 */
static int saveNow(const channel_t *vfo, const uint16_t crc)
{
    // Never store a brightness of 0, to avoid booting with a black screen
    const uint8_t brightness = state.settings.brightness;
    if (brightness == 0)
        state.settings.brightness = 5;
    const long long start = getTick();
    const int ret = writeSettings(&state.settings, vfo, NULL);
    const long long took = getTick() - start;
    state.settings.brightness = brightness;

    // The caller is the UI thread: a long save shows up as a UI stall
    if (took >= SETTINGS_SLOW_SAVE_MS)
        trace_event("settings save %ld ms %d", (long)took, ret);

    noteSave(crc, ret);
    return ret;
}

#ifdef CONFIG_SETTINGS_INI
static bool settingsHeld(void)
{
    if (held && (((uint32_t)getTick() - heldAt) >= SETTINGS_HOLD_MS))
        held = false;

    return held;
}

/*
 * Whether the saving thread has to give up: no flash work while sending.
 */
static bool saveStops(void)
{
    return held || platform_getPttStatus() || rtx_isTransmitting();
}

static void saveCopy(void)
{
    saving->ret = writeSettings(&saving->settings, &saving->vfo, saveStops);
}

static void finishSave(void)
{
    if (saveJob.active == false)
        return;

    fileJob_join(&saveJob);
    noteSave(saving->crc, saving->ret);
    free(saving);
    saving = NULL;
}

bool state_settingsSaving(void)
{
    if (fileJob_isDone(&saveJob))
        finishSave();

    return saveJob.active;
}

/*
 * Copy the settings and have a thread write them.
 *
 * @return false without the memory for it.
 */
static bool startThread(const channel_t *vfo)
{
    saving = malloc(sizeof(*saving));
    if (saving == NULL)
        return false;

    // The host link changes single settings under this lock
    pthread_mutex_lock(&state_mutex);
    saving->settings = state.settings;
    pthread_mutex_unlock(&state_mutex);
    saving->vfo = *vfo;
    saving->crc = crc_ccitt(&saving->settings, sizeof(saving->settings))
                ^ crc_ccitt(&saving->vfo, sizeof(saving->vfo));
    if (saving->settings.brightness == 0)
        saving->settings.brightness = 5;

    if (fileJob_start(&saveJob, "settings", saveCopy, SAVE_STACK_SIZE))
        return true;

    free(saving);
    saving = NULL;
    return false;
}

void state_holdSettings(const bool hold)
{
    heldAt = (uint32_t)getTick();
    held = hold;
    if (hold == false)
        return;

    // The thread gives up before its next write
    pthread_mutex_lock(&fileMutex);
    pthread_mutex_unlock(&fileMutex);
}
#else
bool state_settingsSaving(void)
{
    return false;
}
#endif

bool state_startSettingsSave(const channel_t *vfo)
{
    const uint16_t crc = settingsCrc(vfo);

    if (state_settingsSaving())
        return true;
    if ((crc == savedCrc) || failedBefore(crc))
        return false;

#ifdef CONFIG_SETTINGS_INI
    if (settingsHeld())
        return true;
    if (startThread(vfo))
        return true;
#endif

    saveNow(vfo, crc);
    return false;
}

void state_terminate()
{
    // Never store a brightness of 0 to avoid booting with a black screen
    if (state.settings.brightness == 0) {
        state.settings.brightness = 5;
    }

    // In memory mode state.channel is not the VFO
    channel_t vfo;
    pthread_mutex_lock(&state_mutex);
    gateway_comeBack();
    ui_hostVfoGet(false, &vfo);
    pthread_mutex_unlock(&state_mutex);
#ifdef CONFIG_SETTINGS_INI
    finishSave();
    // Written a moment ago, and no file removed or replaced since
    const bool stored = storedHere && (settingsCrc(&vfo) == savedCrc)
                     && (storedFs == fs_generation());
#else
    const bool stored = false;
#endif
    if (stored == false)
        writeSettings(&state.settings, &vfo, NULL);
    pthread_mutex_destroy(&state_mutex);
}

void state_flushSettings(const channel_t *vfo)
{
    static long long checkedAt;
    static long long changedAt;
    static uint16_t seenCrc;
    static bool primed;

    const long long now = getTick();
    if ((now - checkedAt) < SETTINGS_CHECK_PERIOD_MS)
        return;
    checkedAt = now;

    const uint16_t crc = settingsCrc(vfo);

    // What was loaded at boot is already stored
    if (!primed) {
#ifdef ENABLE_STDIO
        printf("settings: boot load %d, vfo load %d, dmr id %lu, mode %u, "
               "rx %lu\r\n",
               bootSettingsRet, bootVfoRet,
               (unsigned long)state.settings.dmr_id, vfo->mode,
               (unsigned long)vfo->rx_frequency);
#endif
        primed = true;
        seenCrc = crc;
        savedCrc = crc;
#ifdef CONFIG_SETTINGS_FILE
        // Not in the file yet: saved at once
        if (fileBehind)
            savedCrc = (uint16_t)~crc;
#endif
        return;
    }

    if (crc != seenCrc) {
        seenCrc = crc;
        changedAt = now;
        return;
    }

    if (state_settingsSaving())
        return;

    // The same content again only if it was memory that was missing
    if ((failed.ret < 0) && (failed.ret != -ENOMEM) && (failed.crc == crc))
        return;

    // A flash erase stalls the CPU: not while sending or receiving
    if ((crc == savedCrc) || ((now - changedAt) < SETTINGS_SAVE_DELAY_MS)
        || platform_getPttStatus() || rtx_isTransmitting()
        || rtx_rxSquelchOpen())
        return;

    state_startSettingsSave(vfo);
}

int state_saveSettingsNow(const channel_t *vfo)
{
#ifdef CONFIG_SETTINGS_INI
    finishSave();
#endif
    const uint16_t crc = settingsCrc(vfo);

    return (crc == savedCrc) ? 0 : saveNow(vfo, crc);
}

bool state_settingsPending(const channel_t *vfo)
{
    return settingsCrc(vfo) != savedCrc;
}

void state_task()
{
    // Update radio state once every 100ms
    if ((getTick() - lastUpdate) < 100)
        return;

    lastUpdate = getTick();

    pthread_mutex_lock(&state_mutex);

    /*
     * Low-pass filtering with a time constant of 10s when updated at 1Hz
     * Original computation: state.v_bat = 0.02*vbat + 0.98*state.v_bat
     * Peak error is 18mV when input voltage is 49mV.
     *
     * NOTE: GD77 and DM-1801 already have an hardware low-pass filter on the
     * vbat pin. Adding also the digital one seems to cause more troubles than
     * benefits.
     */
    uint16_t vbat = battery_trim(platform_getVbat(), state.settings.vbatTrim);
    // With the knob off it reads 0 V: keep the last value
    if (!platform_pwrButtonStatus())
        vbat = state.v_bat;
#if defined(PLATFORM_GD77) || defined(PLATFORM_DM1801)
    state.v_bat = vbat;
#else
    state.v_bat -= (state.v_bat * 2) / 100;
    state.v_bat += (vbat * 2) / 100;
#endif

    updateHold();
    state.volume = state_volume(platform_getVolumeLevel(), state.volume);

    state.charge = battery_getCharge(state.v_bat);
    state.rssi = rtx_getRssi();

#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
#endif

    pthread_mutex_unlock(&state_mutex);

    ui_pushEvent(EVENT_STATUS, 0);
}

void state_resetSettingsAndVfo()
{
    const uint8_t locked = state.settings.txLock;

    state.settings = default_settings;
    state.settings.txLock = locked; // By its own entry only
    state.channel = cps_getDefaultChannel();
}

#ifdef CONFIG_M17_DEST
void state_m17Command(const char *text, const bool now)
{
    strncpy(state.m17Command, text, sizeof(state.m17Command) - 1);
    state.m17Command[sizeof(state.m17Command) - 1] = '\0';
    state.m17CommandNow = now;
    state.m17CommandGen++;
}
#endif

#ifdef CONFIG_SETTINGS_INI
/*
 * Settings and VFO read from the file over a copy of those in use.
 */
struct reload {
    settings_t settings;
    channel_t vfo;
};

/*
 * Read into a copy: the file system is slow, the state stays unlocked.
 *
 * @param last: store the copy whatever was changed meanwhile.
 * @return 0, -EAGAIN if the state was changed meanwhile, -EBUSY if the
 * radio transmits, or another error.
 */
static int reload(struct reload *copy, struct textReport *report,
                  const bool last)
{
    pthread_mutex_lock(&state_mutex);
    gateway_comeBack();
    copy->settings = state.settings;
    ui_hostVfoGet(false, &copy->vfo);
    ui_hostVfoGet(true, &copy->settings.dualVfoB); // For a file without it
    const uint16_t crc = settingsCrc(&copy->vfo);
    pthread_mutex_unlock(&state_mutex);

    int ret = configFile_load(&copy->settings, &copy->vfo, report);
    if (ret != 0)
        return ret;
    checkTuningSettings(&copy->settings);

    channel_t vfo;
    pthread_mutex_lock(&state_mutex);
    gateway_comeBack();
    ui_hostVfoGet(false, &vfo);
    if (rtx_isTransmitting()) {
        ret = -EBUSY;
    } else if (last || (settingsCrc(&vfo) == crc)) {
        state.settings = copy->settings;
        ui_hostVfoSet(false, &copy->vfo);
        ui_hostVfoSet(true, &copy->settings.dualVfoB);
    } else {
        ret = -EAGAIN;
    }
    pthread_mutex_unlock(&state_mutex);

    return ret;
}

int state_reloadSettings(struct textReport *report)
{
    struct reload *copy = malloc(sizeof(*copy));
    int ret = -EAGAIN;

    if (copy == NULL)
        return -ENOMEM;
    if (rtx_isTransmitting())
        ret = -EBUSY;

    // After a save that runs: the file it leaves is the one to read
    pthread_mutex_lock(&fileMutex);
    // Keys pressed while it reads must not be lost
    for (uint8_t left = 3; (ret == -EAGAIN) && (left > 0); left--)
        ret = reload(copy, report, left == 1);
    // The file may hold lines the radio did not take
    storedHere = false;
    // Asked again once the transmission ends
    held = held && (ret == -EBUSY);
    heldAt = (uint32_t)getTick();
    pthread_mutex_unlock(&fileMutex);

    free(copy);
    return ret;
}

#endif

uint8_t state_volume(const uint8_t knob, const uint8_t previous)
{
    if (state.settings.volumeLock != 0)
        return state.settings.volumeLock;

    /*
     * A 50% average between the previous value and the knob: quick to
     * follow, without the jitter of the knob when it is not moved.
     */
    const uint8_t volume = (uint8_t)(((uint16_t)knob + previous) / 2U);
#ifdef CONFIG_SAFE_START
    return safeStart_volume(&state.settings, state.holdLeft, volume);
#else
    return volume;
#endif
}

void state_ownChannel(void)
{
    gateway_comeBack();
#ifdef CONFIG_EMCOM
    ui_scheduleEnd();
#endif
}

bool state_txAllowed(void)
{
    if (state_rxOnly() || state.txDisable || state_uiBlocksOwn()
        || state_listenOnly() || state_txHeld()
        || converter_txBlocked(&state.settings))
        return false;

    return !state.standby || (state.settings.standbyTx == STANDBY_TX_ALL)
        || (state.settings.txOwn == TX_OWN_DARK);
}

void state_txInhibits(rtxStatus_t *cfg, const channel_t *ch)
{
    const uint8_t dark = state.settings.standbyTx;
    const bool limited = state.standby && (dark != STANDBY_TX_ALL);
    const bool ownPasses = (state.settings.txOwn == TX_OWN_DARK);

    cfg->txDisable = ch->rx_only || (state.settings.txLock != 0)
                  || state.txDisable || state_listenOnly()
                  || converter_txBlocked(&state.settings)
                  || (state.standby && (dark == STANDBY_TX_OFF) && !ownPasses);
    cfg->txRepliesOnly = state.standby && (dark == STANDBY_TX_REPLIES)
                      && !ownPasses;
    cfg->txOwnOnly = limited && ownPasses;
    cfg->txHeld = state_txHeld();
    cfg->uiTxDisable = state.uiTxDisable;
    cfg->pttInMenus = state.pttInMenus;
    cfg->ownInMenus = state.ownInMenus;
}
