/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "core/audio_loop.h"
#include "core/hostlink.h"
#include "core/recorder.h"
#include "core/state.h"
#include "core/usb_sound.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_FM.hpp"

state_t state;
static bool ptt, hostPtt, tail, sending, loopRunning, vox, usbOwned;
static long long tick;
static uint32_t txTime;
static int tailCalls, radioOffCalls, micRequests;
static int recorderEndCalls;
static bool recorderEndWhileRunning;

bool platform_getPttStatus()
{
    return ptt;
}
bool hostlink_ptt()
{
    return hostPtt;
}
void platform_ledOn(led_t)
{
}
void platform_ledOff(led_t)
{
}
void sleepFor(unsigned int, unsigned int)
{
}
long long getTick()
{
    return tick;
}
bool radio_checkRxDigitalSquelch()
{
    return false;
}
void radio_enableRx()
{
}
void radio_enableTx()
{
}
void radio_disableRtx()
{
    radioOffCalls++;
}
void radio_setToneTail(bool enable)
{
    tail = enable;
    tailCalls++;
}
bool rtx_squelchUpdate(const rtxStatus_t *, const bool)
{
    return false;
}
uint32_t rtx_txTimeMs()
{
    return txTime;
}
pathId audioPath_request(enum AudioSource source, enum AudioSink,
                         enum AudioPriority)
{
    if (source == SOURCE_MIC)
        micRequests++;
    return micRequests + 1;
}
void audioPath_release(pathId)
{
}
bool recorder_sending()
{
    return sending;
}
void recorder_fmTxBlock(const int16_t *, size_t)
{
}
void recorder_fmTxEnd()
{
    recorderEndCalls++;
    recorderEndWhileRunning = loopRunning;
}
bool recorder_fmTxSamples(int16_t *, size_t)
{
    return sending;
}
int audioLoop_start(enum audioLoopUser, pathId, pathId, uint32_t, audioLoopTap)
{
    loopRunning = true;
    return 0;
}
int audioLoop_startSource(enum audioLoopUser, pathId, uint32_t, audioLoopSource)
{
    loopRunning = true;
    return 0;
}
void audioLoop_stop(enum audioLoopUser)
{
    loopRunning = false;
}
bool audioLoop_running(enum audioLoopUser)
{
    return loopRunning;
}
bool usbSound_voxActive()
{
    return vox;
}
bool usbSound_txSamples(int16_t *, size_t)
{
    return true;
}
bool usbSound_takeLoop()
{
    usbOwned = vox;
    return usbOwned;
}
void usbSound_giveLoop()
{
    usbOwned = false;
}

static void resetFakes()
{
    state = {};
    ptt = hostPtt = tail = sending = loopRunning = vox = usbOwned = false;
    tick = txTime = 0;
    tailCalls = radioOffCalls = micRequests = 0;
    recorderEndCalls = 0;
    recorderEndWhileRunning = false;
}

TEST_CASE("FM capture ends after its audio loop stops", "[fm][recorder]")
{
    resetFakes();
    ptt = true;
    rtxStatus_t status = {};
    status.fmTxMcu = 1;
    OpMode_FM fm;
    fm.enable();
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(loopRunning);

    SECTION("PTT released")
    {
        ptt = false;
        fm.update(&status, false);
    }
    SECTION("Mode disabled")
    {
        fm.disable();
    }
    REQUIRE(recorderEndCalls == 1);
    REQUIRE_FALSE(recorderEndWhileRunning);
}

TEST_CASE("FM VOX keeps its tail and timer behavior", "[fm]")
{
    resetFakes();
    state.settings.usbSoundTx = USB_TX_AUTO;
    rtxStatus_t status = {};
    status.txToneEn = 1;
    status.toneTailMs = 200;
    OpMode_FM fm;
    fm.enable();
    vox = true;
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(usbOwned);

    SECTION("VOX can resume during the tail")
    {
        vox = false;
        fm.update(&status, false);
        REQUIRE(tail);
        REQUIRE_FALSE(usbOwned);
        vox = true;
        fm.update(&status, false);
        REQUIRE(status.opStatus == TX);
        REQUIRE_FALSE(tail);
        REQUIRE(usbOwned);
    }

    SECTION("Timer holds VOX off until audio goes quiet")
    {
        txTime = TX_LATCH_MAX_S * 1000U;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 0);
        REQUIRE_FALSE(usbOwned);
        txTime = 0;
        fm.update(&status, false);
        REQUIRE(status.opStatus != TX);
        vox = false;
        fm.update(&status, false);
        vox = true;
        fm.update(&status, false);
        REQUIRE(status.opStatus == TX);
    }
}

TEST_CASE("FM tone tail handles TX inhibit and reconfiguration", "[fm]")
{
    resetFakes();
    ptt = true;
    rtxStatus_t status = {};
    status.txToneEn = 1;
    status.toneTailMs = 200;
    OpMode_FM fm;
    fm.enable();
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(micRequests == 1);

    SECTION("Hard or UI inhibit stops TX without starting a tail")
    {
        const bool release = GENERATE(false, true);
        const bool hard = GENERATE(false, true);
        ptt = !release;
        status.txDisable = hard;
        status.uiTxDisable = !hard;
        fm.update(&status, true);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 0);
        if (!release) {
            status.txDisable = 0;
            status.uiTxDisable = 0;
            fm.update(&status, false);
            REQUIRE(status.opStatus != TX);
            ptt = false;
            fm.update(&status, false);
            ptt = true;
            fm.update(&status, false);
            REQUIRE(status.opStatus == TX);
        }
    }

    SECTION("Inhibit during a tail stops it")
    {
        ptt = false;
        fm.update(&status, false);
        REQUIRE(tail);
        status.txDisable = 1;
        fm.update(&status, true);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 1);
    }

    SECTION("Reconfiguration restores the tail and PTT resumes")
    {
        ptt = false;
        fm.update(&status, false);
        REQUIRE(tail);
        const int offBefore = radioOffCalls;
        tail = false;
        fm.update(&status, true);
        REQUIRE(tail);
        REQUIRE(radioOffCalls == offBefore);
        hostPtt = true;
        fm.update(&status, false);
        REQUIRE_FALSE(tail);
        REQUIRE(micRequests == 2);
        REQUIRE(radioOffCalls == offBefore);
    }

    SECTION("Removing the tone or tail ends TX")
    {
        ptt = false;
        fm.update(&status, false);
        const bool tone = GENERATE(false, true);
        if (tone)
            status.txToneEn = 0;
        else
            status.toneTailMs = 0;
        fm.update(&status, true);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 1);
    }

    SECTION("Tail ends at its original deadline")
    {
        ptt = false;
        fm.update(&status, false);
        tick = 199;
        fm.update(&status, true);
        REQUIRE(status.opStatus == TX);
        tick = 200;
        fm.update(&status, true);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 2);
    }
}

TEST_CASE("FM preserves toggle and timer PTT behavior", "[fm]")
{
    resetFakes();
    state.settings.pttToggle = 1;
    rtxStatus_t status = {};
    status.txToneEn = 1;
    status.toneTailMs = 200;
    OpMode_FM fm;
    fm.enable();
    ptt = true;
    fm.update(&status, false);
    ptt = false;
    tick = 100;
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(tailCalls == 0);

    SECTION("Second press ends the latch and starts the tail")
    {
        ptt = true;
        fm.update(&status, false);
        REQUIRE(tail);
        REQUIRE(status.opStatus == TX);
    }

    SECTION("Inhibit cancels the latch without a tail")
    {
        status.txDisable = 1;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 0);
        status.txDisable = 0;
        fm.update(&status, false);
        REQUIRE(status.opStatus != TX);
    }

    SECTION("Timer ends latched TX without a tail")
    {
        txTime = TX_LATCH_MAX_S * 1000U;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 0);
    }
}

TEST_CASE("FM recording send respects inhibit policy", "[fm]")
{
    resetFakes();
    sending = true;
    rtxStatus_t status = {};
    status.uiTxDisable = 1;
    status.txToneEn = 1;
    status.toneTailMs = 200;
    OpMode_FM fm;
    fm.enable();
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(loopRunning);

    SECTION("UI inhibit permits the confirmed send")
    {
        fm.update(&status, true);
        REQUIRE(status.opStatus == TX);
        REQUIRE(loopRunning);
    }

    SECTION("Hard inhibit stops the send without a tail")
    {
        status.txDisable = 1;
        fm.update(&status, true);
        REQUIRE(status.opStatus == OFF);
        REQUIRE_FALSE(loopRunning);
        REQUIRE(tailCalls == 0);
    }

    SECTION("UI inhibit blocks TX once the send ends")
    {
        sending = false;
        loopRunning = false;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(tailCalls == 0);
    }

    SECTION("Completed send starts a tail without an inhibit")
    {
        status.uiTxDisable = 0;
        sending = false;
        loopRunning = false;
        fm.update(&status, false);
        REQUIRE(status.opStatus == TX);
        REQUIRE(tail);
    }
}
