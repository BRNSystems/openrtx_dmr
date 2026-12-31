/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/keyboard.h"
#include "interfaces/display.h"
#include "interfaces/delays.h"
#include "interfaces/cps_io.h"
#include "core/voicePrompts.h"
#include "core/graphics.h"
#include "core/openrtx.h"
#include "core/memory_profiling.h"
#include "core/trace.h"
#include "core/usb_sync.h"
#include "core/threads.h"
#include "core/state.h"
#include "core/ui.h"
#ifdef CONFIG_VOICE_RECORDER
#include "core/recorder.h"
#endif
#ifdef CONFIG_SSTV_SAVE
#include "core/sstv_save.h"
#endif
#ifdef CONFIG_FLASH_FS
#include "core/fs.h"
#include "core/log.h"
#include "core/battery_log.h"
#include "core/fox_history.h"
#include "core/gpx_log.h"
#include "core/gps_survey.h"
#include "core/msg_contacts.h"
#endif
#ifdef CONFIG_EVENT_LOG
#include "core/crash_event.h"
#include "core/eventlog.h"
#include "core/http_pages.h"
#include "core/ook_presets.h"
#include "core/pocsag_rx.h"
#endif
#ifdef CONFIG_SCRIPT
#include "core/script_run.h"
#endif
#ifdef PLATFORM_LINUX
#include <stdlib.h>
#endif
#ifdef CONFIG_SETTINGS_INI
#include "core/codeplug_csv.h"
#endif
#include <errno.h>

extern void *main_thread(void *arg);

void openrtx_init()
{
    state.devStatus = STARTUP;

    platform_init();    // Initialize low-level platform drivers
    trace_init();       // After the platform: the crash log reads the reset

    #ifdef CONFIG_FLASH_FS
    // Before the state: the settings may be in a file. A volume is only
    // formatted on the user's request, never here: without one the settings
    // come from the NVM and the log keeps its lines in RAM
    int fsRet = fs_mount();
    #endif

    state_init();       // Initialize radio state

    #ifdef CONFIG_FLASH_FS
    log_init(log_ringSize(state.settings.log_ring));
    log_setLevel(state.settings.log_level);
    log_write(LOG_LEVEL_INFO, "boot", "OpenRTX %s", GIT_VERSION);
    if(fsRet == 0)
        log_write(LOG_LEVEL_INFO, "fs", "mounted");
    else
        log_write(LOG_LEVEL_WARN, "fs", "not mounted: %d", fsRet);
    #ifdef CONFIG_OOK
    // The OOK presets left settings_t for a file: make it once
    if ((fsRet == 0) && (ookPresets_migrate(&state.settings) == 0))
        log_write(LOG_LEVEL_INFO, "ook", "presets written to a file");
    ookPresets_activate(state.settings.ook_selected_profile);
    #endif
    #ifdef CONFIG_SMS_HISTORY
    // The text modes' messages left the settings for the messenger
    if ((fsRet == 0) && (msgQuick_import(&state.settings) == 0))
        log_write(LOG_LEVEL_INFO, "msg", "texts added to the quick texts");
    #endif
    #if defined(CONFIG_POCSAG) && defined(CONFIG_DATA_RX)
    pocsagRx_init();
    pocsagRx_loadRics(NULL);
    #endif
    #endif
    #ifdef CONFIG_EVENT_LOG
    eventlog_init();
    eventlog_setEnabled(state.settings.event_log);
    crashEvent_report();
    #endif

    #ifdef CONFIG_SSTV_SAVE
    sstvSave_init();    // Received SSTV pictures to files, as the setting says
    #endif

    gfx_init();         // Initialize display and graphics driver
    kbd_init();         // Initialize keyboard driver
    ui_init();          // Initialize user interface
    vp_init();          // Initialize voice prompts
    #ifdef CONFIG_SCRIPT
    // A key held at power-on keeps the scripts from starting. The knob may
    // seem turned at its first reading
    script_init((kbd_getKeys() & ~(KNOB_LEFT | KNOB_RIGHT)) != 0);
    #endif
    #ifdef CONFIG_SCREEN_CONTRAST
    display_setContrast(state.settings.contrast);
    #endif

    // Load codeplug from nonvolatile memory, create a new one in case of failure.
    if(cps_open(NULL) < 0)
    {
        cps_create(NULL);
        if(cps_open(NULL) < 0)
        {
            // Unrecoverable error
            #ifdef PLATFORM_LINUX
            exit(-1);
            #else
            // TODO: implement error handling for non-linux targets
            while(1) ;
            #endif
        }
    }

    #if defined(CONFIG_FLASH_FS) && defined(CONFIG_SETTINGS_INI)
    // The codeplug as CSV files from the first start on, not only once USB
    // Files has been opened: README.txt is written last
    struct fsInfo info;
    if ((fsRet == 0) && (fs_stat(CODEPLUG_CSV_README, &info) == -ENOENT)) {
        const int ret = codeplugCsv_export();
        log_write(LOG_LEVEL_INFO, "config", "codeplug exported: %d", ret);
    }
    #endif

    // Display splash screen, turn on backlight after a suitable time to
    // hide random pixels during render process
    ui_drawSplashScreen();
    gfx_render();
    sleepFor(0u, 30u);
    display_setBacklightLevel(state.settings.brightness);
}

void *openrtx_run(void *arg)
{
    (void) arg;

    state.devStatus = RUNNING;

    // Start the OpenRTX threads
    create_threads();

    // Jump to the device management thread
    main_thread(NULL);

    // Let UI and RTX release their devices before the platform is terminated.
    join_threads();

    #ifdef CONFIG_VOICE_RECORDER
    recorder_terminate();
    #endif

    #ifdef CONFIG_USB_MTP
    // What the PC changed is applied before the settings are saved over it
    usbSync_finish();
    #endif

    // Device thread terminated, complete shutdown sequence. The settings
    // may go to a file: saved before the volume is unmounted
    state_terminate();

    #ifdef CONFIG_EVENT_LOG
    eventlog_flush();
    #endif
    #ifdef CONFIG_SCRIPT
    script_terminate();
    #endif
    #ifdef CONFIG_FLASH_FS
    gpxLog_flush();
    gpsSurvey_flush();
    #ifdef CONFIG_FOX_HISTORY
    foxLog_update(false, NULL, 0);
    #endif
    #ifdef CONFIG_BATTERY_LOG
    batteryLog_flush();
    #endif
    #ifdef CONFIG_NET_SERVICES
    httpPages_close();
    #endif
    log_stop();
    fs_unmount();
    #endif

    platform_terminate();

    memprof_finishThread();
    return NULL;
}
