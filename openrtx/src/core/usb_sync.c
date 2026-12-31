/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_sync.h"

#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include "core/codeplug_csv.h"
#include "core/config_sync.h"
#include "core/event.h"
#include "core/file_job.h"
#include "core/state.h"
#include "core/ui.h"
#include "rtx/rtx.h"

/*
 * As the host link thread, which runs the same export and import: the
 * deepest path writes the codeplug through littlefs.
 */
#define STACK_SIZE 4608U

/**
 * What the thread does.
 */
enum syncJob {
    JOB_NONE = 0,
    JOB_EXPORT,
    JOB_APPLY,
};

static bool openAsked;        ///< Files to be written and shown.
static bool applyAsked;       ///< Files to be compared and read.
static bool compared;         ///< changed is valid.
static uint8_t changed;       ///< Left to apply, enum configFile bits.
static enum syncJob job;      ///< Started and not yet joined.
static struct fileJob worker; ///< Its thread, idle if it had none.
static bool saving; ///< The settings are being stored, before the export.

/*
 * Apply what the PC changed. What finds the radio transmitting stays in
 * changed.
 */
static void applyFiles(void)
{
    if (compared == false) {
        changed = configSync_changed();
        compared = true;
    }

    if ((changed & CONFIG_FILE_SETTINGS) != 0) {
        const int ret = state_reloadSettings(NULL);
        if (ret == -EBUSY)
            return;
        changed &= (uint8_t)~CONFIG_FILE_SETTINGS;
        if (ret == 0)
            ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_SETTINGS, 0));
    }

    if (((changed & CONFIG_FILE_CODEPLUG) == 0) || rtx_isTransmitting())
        return;
    codeplugCsv_import(changed & CONFIG_FILE_CODEPLUG, !state.settings.csvMerge,
                       NULL);
    changed = 0;
    ui_pushEvent(EVENT_HOST, HOST_EVENT(HOST_EVENT_CODEPLUG, 0));
}

static void runJob(void)
{
    if (job == JOB_EXPORT) {
        codeplugCsv_export();
        configSync_mark();
    } else {
        applyFiles();
    }
}

static void startJob(const enum syncJob next)
{
    job = next;
    if (!fileJob_start(&worker, "usb sync", runJob, STACK_SIZE))
        runJob();
}

/*
 * @return true if the files are to be shown.
 */
static bool endJob(void)
{
    const enum syncJob ended = job;

    fileJob_join(&worker);
    job = JOB_NONE;

    if (ended == JOB_APPLY) {
        applyAsked = changed != 0;
        return false;
    }

    const bool show = openAsked;
    openAsked = false;
    return show;
}

void usbSync_open(void)
{
    openAsked = true;
}

void usbSync_close(const bool shown)
{
    openAsked = false;
    if (shown) {
        applyAsked = true;
        compared = false;
    }
}

bool usbSync_poll(const channel_t *vfo, const bool transmitting)
{
    if (job != JOB_NONE) {
        const bool ended = !worker.active || fileJob_isDone(&worker);
        return ended ? endJob() : false;
    }

    // A save on its way comes first: the files must not change under the PC
    saving = !transmitting && state_settingsSaving();
    if (transmitting || saving)
        return false;

    if (applyAsked) {
        startJob(JOB_APPLY);
    } else if (openAsked) {
        // What changed goes in the file first. If it cannot be saved the PC
        // sees the old file
        if (state_startSettingsSave(vfo)) {
            saving = true;
            return false;
        }
        startJob(JOB_EXPORT);
    }

    return false;
}

enum usbSyncPhase usbSync_phase(void)
{
    if (job != JOB_NONE)
        return (job == JOB_EXPORT) ? USB_SYNC_EXPORT : USB_SYNC_APPLY;

    if (openAsked && saving)
        return USB_SYNC_EXPORT;

    return (openAsked || applyAsked) ? USB_SYNC_WAITING : USB_SYNC_IDLE;
}

void usbSync_finish(void)
{
    openAsked = false;
    if (job != JOB_NONE)
        endJob();
    if (applyAsked) {
        applyFiles();
        applyAsked = false;
    }
}
