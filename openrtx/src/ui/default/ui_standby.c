/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_STANDBY

#include "core/scan.h"
#include "core/script_run.h"
#include "core/state.h"
#include "ui/ui_default.h"
#include "ui/ui_dual.h"
#include "ui/ui_field.h"
#include "ui/ui_scan.h"

#define SCRIPT_NAME "dark"

static uint8_t started = STANDBY_START_NOTHING; ///< What standby started.

static void askScript(const uint8_t ask)
{
#ifdef CONFIG_SCRIPT
    script_request(ask, SCRIPT_NAME);
#else
    (void)ask;
#endif
}

void _ui_standbyEnter(bool *sync_rtx)
{
    started = state.settings.standbyStart;

    switch (started) {
        case STANDBY_START_SCAN:
            // Left alone if it runs already
            if (ui_scanRunning()) {
                started = STANDBY_START_NOTHING;
                break;
            }
#ifdef CONFIG_EMCOM
            if (_ui_scheduleDeferScan())
                break;
#endif
            ui_scanHostRequest((state.ui_screen == MAIN_MEM) ?
                                   SCAN_REQUEST_START_MEM :
                                   SCAN_REQUEST_START_VFO,
                               sync_rtx);
            break;
        case STANDBY_START_DUAL:
            ui_dualForce(true);
            break;
        case STANDBY_START_SCRIPT:
            askScript(SCRIPT_ASK_START);
            break;
        default:
            break;
    }
}

void _ui_standbyLeave(bool *sync_rtx)
{
    switch (started) {
        case STANDBY_START_SCAN:
            ui_scanHostRequest(SCAN_REQUEST_STOP, sync_rtx);
            break;
        case STANDBY_START_DUAL:
            ui_dualForce(false);
            break;
        case STANDBY_START_SCRIPT:
            askScript(SCRIPT_ASK_STOP);
            break;
        default:
            break;
    }

    started = STANDBY_START_NOTHING;
}

#endif
