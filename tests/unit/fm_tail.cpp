/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <string>

#include "core/audio_loop.h"
#include "core/dtmf_keys.h"
#include "core/fm_rx_filter.h"
#include "core/fm_rxid.h"
#include "core/mdc_tx.h"
#include "core/hostlink.h"
#include "core/recorder.h"
#include "core/roger_beep.h"
#include "core/rx_filter.h"
#include "core/selcall.h"
#include "core/state.h"
#include "core/usb_sound.h"
#include "interfaces/platform.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_FM.hpp"
#include "core/voicePrompts.h"

state_t state;
static bool ptt, hostPtt, tail, sending, loopRunning, vox, usbOwned;
static long long tick;
static uint32_t txTime;
static int tailCalls, radioOffCalls, micRequests;
static int recorderEndCalls;
static int beepFreq; // Tone generator on the TX audio, -1: microphone
static int beepCalls;
static bool recorderEndWhileRunning;

bool platform_getPttStatus()
{
    return ptt;
}
bool hostlink_ptt()
{
    return hostPtt;
}
static bool ledLit[2]; // GREEN and RED
void rtx_ledOn(const led_t led)
{
    ledLit[led] = true;
}
void rtx_ledOff(const led_t led)
{
    ledLit[led] = false;
}
void sleepFor(unsigned int, unsigned int)
{
}
long long getTick()
{
    return tick;
}
static bool toneHeard;
bool radio_checkRxDigitalSquelch()
{
    return toneHeard;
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
void radio_setTxBeep(const uint16_t freqHz)
{
    beepFreq = freqHz;
    beepCalls++;
}
void radio_endTxBeep()
{
    beepFreq = -1;
}
static bool lineIn; // The TX audio comes from the MCU
void radio_setTxLineIn(const bool line)
{
    lineIn = line;
}
void radio_setToneTail(bool enable)
{
    tail = enable;
    tailCalls++;
}
static bool signal;
bool rtx_squelchUpdate(const rtxStatus_t *, const bool)
{
    return signal;
}
uint32_t rtx_txTimeMs()
{
    return txTime;
}
static constexpr pathId DIRECT_PATH = 50;
static bool directOpen; // Received audio past the MCU to the speaker

pathId audioPath_request(enum AudioSource source, enum AudioSink sink,
                         enum AudioPriority)
{
    if ((source == SOURCE_RTX) && (sink == SINK_SPK)) {
        directOpen = true;
        return DIRECT_PATH;
    }
    if (source == SOURCE_MIC)
        micRequests++;
    return micRequests + 1;
}
void audioPath_release(pathId id)
{
    if (id == DIRECT_PATH)
        directOpen = false;
}
static bool filterWanted;  // The settings
static bool filterFree;    // It can start
static bool filterRunning; // ... and runs

bool rxFilter_wanted(const settings_t *)
{
    return filterWanted;
}
bool fmRxFilter_start(void)
{
    REQUIRE_FALSE(directOpen);
    REQUIRE_FALSE(filterRunning);
    filterRunning = filterWanted && filterFree;
    return filterRunning;
}
bool fmRxFilter_running(void)
{
    return filterRunning && filterWanted;
}
void fmRxFilter_stop(void)
{
    filterRunning = false;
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
static audioLoopTap micTap;        // Tap of the loop started last
static enum audioLoopUser micUser; // ... and its user

int audioLoop_start(enum audioLoopUser user, pathId, pathId, uint32_t,
                    audioLoopTap tap)
{
    loopRunning = true;
    micTap = tap;
    micUser = user;
    return 0;
}
static audioLoopSource loopSource; // Source of the loop started last
static bool sourceFails;           // The loop does not start

int audioLoop_startSource(enum audioLoopUser, pathId, uint32_t,
                          audioLoopSource source)
{
    if (sourceFails)
        return -ENOMEM;

    loopRunning = true;
    loopSource = source;
    return 0;
}
static bool hostAudio; // The PC has sent a frame

bool hostlink_takeAudio(int16_t *pcm)
{
    if (hostAudio)
        std::fill_n(pcm, HOSTLINK_AUDIO_SAMPLES, int16_t(1234));
    return hostAudio;
}
void audioLoop_stop(enum audioLoopUser)
{
    loopRunning = false;
}
bool audioLoop_busy()
{
    return false;
}
bool vp_isPlaying()
{
    return false;
}
static bool beeping;
bool vp_isBeeping()
{
    return beeping;
}
void fmRxId_pause(void)
{
}
bool audioLoop_running(enum audioLoopUser)
{
    return loopRunning;
}
bool usbSound_voxActive(const uint32_t)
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

static std::string codeHeard; // Received code not taken yet
static bool codeTones;        // ... is a 5-tone ID

void fmRxId_update(const uint8_t, const uint8_t, const uint8_t, const uint8_t,
                   const bool, const bool, const uint32_t)
{
}
bool fmRxId_takeCode(char id[FM_RXID_BYTES], bool *tones)
{
    strcpy(id, codeHeard.c_str());
    *tones = codeTones;
    codeHeard.clear();
    return id[0] != '\0';
}
void fmRxId_stop(void)
{
}
bool fmRxId_takeAlert(const char *, char *, const size_t, char *, const size_t)
{
    return false;
}
bool fmRxId_takeCall(struct dscCall *)
{
    return false;
}
void fmRxId_get(char id[FM_RXID_BYTES])
{
    id[0] = '\0';
}

static int bursts;        // MDC1200 IDs started
static bool burstRelease; // ... the last one at release
static bool burstHeld;    // ... and not freed yet

bool mdcTx_sendsAt(const uint8_t when, const bool release)
{
    return (when == MDC_TX_AT_BOTH)
        || (when == (release ? MDC_TX_AT_RELEASE : MDC_TX_AT_PRESS));
}
int mdcTx_start(const char *id, const bool release, const uint8_t)
{
    if (id[0] == '\0')
        return -EINVAL;
    bursts++;
    burstRelease = release;
    burstHeld = true;
    return 0;
}
bool mdcTx_samples(int16_t *, size_t)
{
    return true;
}
void mdcTx_stop(void)
{
    REQUIRE_FALSE(loopRunning);
    burstHeld = false;
}

static void resetFakes()
{
    micTap = nullptr;
    beeping = signal = false;
    directOpen = filterWanted = filterRunning = false;
    filterFree = true;
    bursts = 0;
    burstHeld = false;
    state = {};
    ptt = hostPtt = tail = sending = loopRunning = vox = usbOwned = false;
    tick = txTime = 0;
    tailCalls = radioOffCalls = micRequests = 0;
    recorderEndCalls = 0;
    recorderEndWhileRunning = false;
    beepFreq = -1;
    beepCalls = 0;
    lineIn = false;
}

/*
 * Power of a frequency in a block at 8 kHz, by correlation.
 */
static float power(const int16_t *samples, const size_t count, const float hz)
{
    float re = 0.0f;
    float im = 0.0f;

    for (size_t i = 0; i < count; i++) {
        const float angle = 2.0f * 3.14159265f * hz * i / 8000.0f;
        re += samples[i] * cosf(angle);
        im += samples[i] * sinf(angle);
    }

    return sqrtf((re * re) + (im * im)) / count;
}

TEST_CASE("FM sends the digits typed during an over", "[fm][dtmf]")
{
    resetFakes();
    rtxStatus_t status = {};
    OpMode_FM fm;
    int16_t block[AUDIO_LOOP_SAMPLES];

    fm.enable();
    dtmfKeys_press('1'); // Typed before the over: forgotten
    fm.update(&status, false);
    REQUIRE(status.opStatus == RX);
    REQUIRE_FALSE(dtmfKeys_pending());
    ptt = true;
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE_FALSE(lineIn);

    const int offCalls = radioOffCalls;
    dtmfKeys_press('5');
    fm.update(&status, false);
    REQUIRE(lineIn);
    REQUIRE(loopRunning);

    // 50 ms of silence, then 770 and 1336 Hz (ITU-T Q.23)
    for (int i = 0; i < 5; i++)
        REQUIRE(loopSource(block, AUDIO_LOOP_SAMPLES));
    REQUIRE(power(block, AUDIO_LOOP_SAMPLES, 770) > 1000);
    REQUIRE(power(block, AUDIO_LOOP_SAMPLES, 1336) > 1000);
    REQUIRE(power(block, AUDIO_LOOP_SAMPLES, 941) < 500);

    SECTION("then the microphone comes back")
    {
        int blocks = 0;
        while (loopSource(block, AUDIO_LOOP_SAMPLES))
            blocks++;
        // The rest of the digit and half a second for the next
        REQUIRE(blocks > 25);
        REQUIRE(blocks < 40);
        loopRunning = false;
        fm.update(&status, false);
        REQUIRE_FALSE(lineIn);
        REQUIRE(status.opStatus == TX);
        REQUIRE(radioOffCalls == offCalls);
    }

    SECTION("a digit is finished after the PTT is released")
    {
        ptt = false;
        fm.update(&status, false);
        REQUIRE(status.opStatus == TX);
        for (int i = 0; i < 12; i++)
            loopSource(block, AUDIO_LOOP_SAMPLES);
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(status.fmTxMcu == 0);
        REQUIRE_FALSE(loopRunning);
    }

    SECTION("TX inhibited ends it at once")
    {
        status.txDisable = 1;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE_FALSE(loopRunning);
    }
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
        ptt = true;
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

TEST_CASE("Roger beep patterns", "[fm][roger]")
{
    struct rogerNote note;

    REQUIRE_FALSE(rogerBeep_note(ROGER_BEEP_OFF, 0, &note));
    REQUIRE_FALSE(rogerBeep_note(ROGER_BEEP_COUNT, 0, &note));
    REQUIRE_FALSE(rogerBeep_note(7, 0, &note));
    REQUIRE(rogerBeep_name(7) == rogerBeep_name(ROGER_BEEP_OFF));

    REQUIRE(rogerBeep_note(ROGER_BEEP_SINGLE, 0, &note));
    REQUIRE(note.freqHz == 1000);
    REQUIRE(note.ms == 150);
    REQUIRE_FALSE(rogerBeep_note(ROGER_BEEP_SINGLE, 1, &note));

    // K: dah, gap, dit, gap, dah
    REQUIRE(rogerBeep_note(ROGER_BEEP_K, 1, &note));
    REQUIRE(note.freqHz == 0);
    REQUIRE(rogerBeep_note(ROGER_BEEP_K, 4, &note));
    REQUIRE(note.ms == 180);
    REQUIRE_FALSE(rogerBeep_note(ROGER_BEEP_K, 5, &note));
}

TEST_CASE("FM roger beep at PTT release", "[fm][roger]")
{
    resetFakes();
    ptt = true;
    rtxStatus_t status = {};
    status.rogerBeep = ROGER_BEEP_HIGH_LOW;
    OpMode_FM fm;
    fm.enable();
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(beepCalls == 0);

    ptt = false;
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(beepFreq == 1200);

    SECTION("Notes in turn, then unkey")
    {
        tick = 89;
        fm.update(&status, false);
        REQUIRE(beepFreq == 1200);
        tick = 90;
        fm.update(&status, false);
        REQUIRE(beepFreq == 800);
        tick = 180;
        fm.update(&status, false);
        REQUIRE(beepFreq == -1);
        REQUIRE(status.opStatus == OFF);
    }

    SECTION("Then the tone tail")
    {
        status.txToneEn = 1;
        status.toneTailMs = 200;
        tick = 90;
        fm.update(&status, false);
        tick = 180;
        fm.update(&status, false);
        REQUIRE(beepFreq == -1);
        REQUIRE(tail);
        REQUIRE(status.opStatus == TX);
        tick = 380;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
    }

    SECTION("PTT again cuts the beep, carrier kept")
    {
        const int offBefore = radioOffCalls;
        ptt = true;
        fm.update(&status, false);
        REQUIRE(beepFreq == -1);
        REQUIRE(status.opStatus == TX);
        REQUIRE(micRequests == 2);
        REQUIRE(radioOffCalls == offBefore);
    }

    SECTION("Reconfiguration puts the note back")
    {
        beepFreq = -1;
        fm.update(&status, true);
        REQUIRE(beepFreq == 1200);
    }

    SECTION("TX inhibit ends it at once")
    {
        status.txDisable = 1;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
    }
}

TEST_CASE("FM timer end sends no roger beep", "[fm][roger]")
{
    resetFakes();
    state.settings.pttToggle = 1;
    rtxStatus_t status = {};
    status.rogerBeep = ROGER_BEEP_SINGLE;
    OpMode_FM fm;
    fm.enable();
    ptt = true;
    fm.update(&status, false);
    ptt = false;
    tick = 100;
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    txTime = TX_LATCH_MAX_S * 1000U;
    fm.update(&status, false);
    REQUIRE(status.opStatus == OFF);
    REQUIRE(beepCalls == 0);
}

TEST_CASE("5-tone IDs with the repeat tone", "[fm][selcall]")
{
    struct rogerNote note;

    REQUIRE_FALSE(selcall_note(SELCALL_OFF, "12345", 0, &note));
    REQUIRE_FALSE(selcall_note(SELCALL_COUNT, "12345", 0, &note));
    REQUIRE_FALSE(selcall_note(SELCALL_CCIR, "12345", 5, &note));
    REQUIRE_FALSE(selcall_note(SELCALL_CCIR, "12a45", 2, &note));
    REQUIRE_FALSE(selcall_note(SELCALL_CCIR, "12a45", 0, &note));
    REQUIRE_FALSE(selcall_note(SELCALL_CCIR, "123\0\0", 0, &note));

    REQUIRE(selcall_note(SELCALL_ZVEI1, "01234", 0, &note));
    REQUIRE(note.freqHz == 2400);
    REQUIRE(note.ms == 70);
    REQUIRE(selcall_note(SELCALL_EEA, "01234", 4, &note));
    REQUIRE(note.freqHz == 1358);
    REQUIRE(note.ms == 40);

    // "11123": 1, repeat, 1, 2, 3
    const uint16_t sent[] = { 1124, 2110, 1124, 1197, 1275 };
    for (size_t i = 0; i < 5; i++) {
        REQUIRE(selcall_note(SELCALL_CCIR, "11123", i, &note));
        REQUIRE(note.freqHz == sent[i]);
        REQUIRE(note.ms == 100);
    }

    REQUIRE(selcall_sendsAt(SELCALL_AT_PRESS, false));
    REQUIRE_FALSE(selcall_sendsAt(SELCALL_AT_PRESS, true));
    REQUIRE(selcall_sendsAt(SELCALL_AT_RELEASE, true));
    REQUIRE(selcall_sendsAt(SELCALL_AT_BOTH, false));
    REQUIRE(selcall_sendsAt(SELCALL_AT_BOTH, true));
    REQUIRE_FALSE(selcall_sendsAt(SELCALL_AT_NEVER, false));
    REQUIRE_FALSE(selcall_sendsAt(SELCALL_AT_NEVER, true));
}

static void setId(rtxStatus_t *status, const char *id, const uint8_t when)
{
    memcpy(status->selcallId, id, sizeof(status->selcallId));
    status->selcallStd = SELCALL_CCIR;
    status->selcallWhen = when;
}

TEST_CASE("FM 5-tone ID at PTT press", "[fm][selcall]")
{
    resetFakes();
    rtxStatus_t status = {};
    setId(&status, "12234", SELCALL_AT_PRESS);
    OpMode_FM fm;
    fm.enable();
    ptt = true;
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(beepFreq == 0);     // Carrier alone, the receiver settles
    tick = 200;
    fm.update(&status, false);
    REQUIRE(beepFreq == 1124);
    REQUIRE(micRequests == 1);

    // Letting go does not cut the ID
    ptt = false;
    tick = 300;
    fm.update(&status, false);
    REQUIRE(beepFreq == 1197);
    tick = 400;
    fm.update(&status, false);
    REQUIRE(beepFreq == 2110);
    REQUIRE(status.opStatus == TX);

    SECTION("Microphone back after the ID")
    {
        ptt = true;
        // One tone per update: 3, 4, then the microphone
        for (tick = 500; tick <= 700; tick += 100)
            fm.update(&status, false);
        REQUIRE(beepFreq == -1);
        REQUIRE(status.opStatus == TX);
    }

    SECTION("Released during the ID: the over ends after it")
    {
        // One tone per update: 3, 4, then the microphone
        for (tick = 500; tick <= 700; tick += 100)
            fm.update(&status, false);
        REQUIRE(beepFreq == -1);
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
    }
}

TEST_CASE("FM 5-tone ID at release, then the roger beep", "[fm][selcall]")
{
    resetFakes();
    rtxStatus_t status = {};
    setId(&status, "55555", SELCALL_AT_RELEASE);
    status.rogerBeep = ROGER_BEEP_SINGLE;
    OpMode_FM fm;
    fm.enable();
    ptt = true;
    fm.update(&status, false);
    REQUIRE(beepCalls == 0);
    ptt = false;
    fm.update(&status, false);
    REQUIRE(beepFreq == 1446);

    SECTION("ID, roger beep, unkey")
    {
        const uint16_t sent[] = { 2110, 1446, 2110, 1446 };
        for (size_t i = 0; i < 4; i++) {
            tick += 100;
            fm.update(&status, false);
            REQUIRE(beepFreq == sent[i]);
        }
        tick += 100;
        fm.update(&status, false);
        REQUIRE(beepFreq == 1000);
        tick += 150;
        fm.update(&status, false);
        REQUIRE(beepFreq == -1);
        REQUIRE(status.opStatus == OFF);
    }

    SECTION("PTT again cuts the ID")
    {
        ptt = true;
        fm.update(&status, false);
        REQUIRE(beepFreq == -1);
        REQUIRE(status.opStatus == TX);
        REQUIRE(micRequests == 2);
    }
}

static void setMdc(rtxStatus_t *status, const uint8_t when)
{
    memcpy(status->mdcId, "1234", 4);
    status->mdcTx = when;
}

TEST_CASE("FM MDC1200 ID at PTT press and release", "[fm][mdc]")
{
    resetFakes();
    rtxStatus_t status = {};
    setMdc(&status, MDC_TX_AT_BOTH);
    OpMode_FM fm;
    fm.enable();
    ptt = true;
    fm.update(&status, false);
    REQUIRE(status.opStatus == TX);
    REQUIRE(status.fmTxMcu == 1);
    REQUIRE(bursts == 1);
    REQUIRE_FALSE(burstRelease);
    REQUIRE(micRequests == 0);

    // The microphone waits for the end of the ID
    fm.update(&status, false);
    REQUIRE(micRequests == 0);

    SECTION("a whole over")
    {
        loopRunning = false;
        fm.update(&status, false);
        REQUIRE_FALSE(burstHeld);
        REQUIRE(micRequests == 1);
        REQUIRE(loopRunning);
        const int offBefore = radioOffCalls;
        ptt = false;
        fm.update(&status, false);
        REQUIRE(bursts == 2);
        REQUIRE(burstRelease);
        REQUIRE(status.opStatus == TX);

        SECTION("to its end")
        {
            fm.update(&status, false);
            REQUIRE(status.opStatus == TX);
            REQUIRE(radioOffCalls == offBefore);
            loopRunning = false;
            fm.update(&status, false);
            REQUIRE(status.opStatus == OFF);
            REQUIRE(status.fmTxMcu == 0);
        }
        SECTION("before the roger beep")
        {
            status.rogerBeep = 1;
            loopRunning = false;
            fm.update(&status, false);
            REQUIRE(status.opStatus == TX);
            REQUIRE(beepFreq > 0);
            status.txDisable = 1;
        }
        SECTION("cut by the PTT")
        {
            ptt = true;
            fm.update(&status, false);
            REQUIRE(micRequests == 2);
            REQUIRE(status.opStatus == TX);
            REQUIRE(radioOffCalls == offBefore);
        }
    }

    SECTION("a PTT let go during the ID")
    {
        ptt = false;
        fm.update(&status, false);
        REQUIRE(bursts == 1);
        loopRunning = false;
        fm.update(&status, false);
        fm.update(&status, false);
        REQUIRE(bursts == 2);
        REQUIRE(burstRelease);
        loopRunning = false;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
    }

    SECTION("the 5-tone ID after it")
    {
        setId(&status, "12345", SELCALL_AT_PRESS);
        REQUIRE(beepFreq == -1);
        loopRunning = false;
        fm.update(&status, false);
        REQUIRE(beepFreq == 0);
        tick += 200;
        fm.update(&status, false);
        REQUIRE(beepFreq == 1124);
    }

    SECTION("TX inhibit")
    {
        status.txDisable = 1;
        fm.update(&status, true);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(bursts == 1);
    }

    SECTION("the timer")
    {
        state.settings.tx_timer = 1;
        state.settings.txTimerEnd = 1;
        txTime = 3600 * 1000;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(bursts == 1);
    }

    fm.disable();
    REQUIRE_FALSE(burstHeld);
}

TEST_CASE("FM MDC1200 ID only where it belongs", "[fm][mdc]")
{
    resetFakes();
    rtxStatus_t status = {};
    OpMode_FM fm;
    fm.enable();

    SECTION("off")
    {
        setMdc(&status, MDC_TX_OFF);
        ptt = true;
        fm.update(&status, false);
        REQUIRE(status.fmTxMcu == 0);
        REQUIRE(micRequests == 1);
        ptt = false;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(bursts == 0);
    }
    SECTION("no ID set")
    {
        status.mdcTx = MDC_TX_AT_BOTH;
        ptt = true;
        fm.update(&status, false);
        REQUIRE(status.opStatus == TX);
        REQUIRE(micRequests == 1);
        ptt = false;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(bursts == 0);
    }
    SECTION("at release only")
    {
        setMdc(&status, MDC_TX_AT_RELEASE);
        ptt = true;
        fm.update(&status, false);
        REQUIRE(bursts == 0);
        REQUIRE(micRequests == 1);
        ptt = false;
        fm.update(&status, false);
        REQUIRE(bursts == 1);
    }
    SECTION("the VOX")
    {
        setMdc(&status, MDC_TX_AT_BOTH);
        state.settings.usbSoundTx = USB_TX_AUTO;
        vox = true;
        fm.update(&status, false);
        REQUIRE(status.opStatus == TX);
        vox = false;
        fm.update(&status, false);
        REQUIRE(status.opStatus == OFF);
        REQUIRE(bursts == 0);
    }
    SECTION("TX disabled")
    {
        setMdc(&status, MDC_TX_AT_BOTH);
        status.txDisable = 1;
        ptt = true;
        fm.update(&status, false);
        REQUIRE(status.opStatus != TX);
        REQUIRE(bursts == 0);
    }

    fm.disable();
}

/*
 * Run the mode for some time, the microphone at a level.
 */
static void micFor(OpMode_FM &fm, rtxStatus_t &status, const int16_t level,
                   const int ms)
{
    int16_t block[160];
    for (size_t i = 0; i < 160; i++)
        block[i] = (i % 2 == 0) ? level : -level;

    for (int t = 0; t < ms; t += 20) {
        tick += 20;
        if (loopRunning && (micTap != nullptr))
            micTap(block, 160);
        fm.update(&status, false);
    }
}

static void startVox(OpMode_FM &fm, rtxStatus_t &status, const uint8_t level)
{
    resetFakes();
    tick = 5000;
    state.settings.voxLevel = level;
    state.settings.voxHang = VOX_HANG_1S;
    fm.enable();
    status.opStatus = OFF;
    micFor(fm, status, 5, 1000);
}

TEST_CASE("Speech keys FM, and silence ends the over", "[fm][vox]")
{
    OpMode_FM fm;
    rtxStatus_t status = {};
    startVox(fm, status, 5);
    REQUIRE(status.opStatus == RX);
    REQUIRE(micUser == AUDIO_LOOP_MIC_VOX);

    // A click does not key
    micFor(fm, status, 5000, 40);
    micFor(fm, status, 5, 500);
    REQUIRE(status.opStatus == RX);

    micFor(fm, status, 400, 200);
    REQUIRE(status.opStatus == TX);
    REQUIRE(micUser == AUDIO_LOOP_FM_TX);
    REQUIRE(status.fmTxMcu == 1);

    // Between two words it stays
    micFor(fm, status, 5, 800);
    REQUIRE(status.opStatus == TX);
    micFor(fm, status, 400, 200);
    micFor(fm, status, 5, 800);
    REQUIRE(status.opStatus == TX);
    micFor(fm, status, 5, 400);
    REQUIRE(status.opStatus != TX);
    REQUIRE(status.fmTxMcu == 0);
    micFor(fm, status, 5, 2000);
    REQUIRE(status.opStatus == RX);
}

TEST_CASE("The VOX does not key when it must not", "[fm][vox]")
{
    OpMode_FM fm;
    rtxStatus_t status = {};

    SECTION("Off")
    {
        startVox(fm, status, 0);
        micFor(fm, status, 20000, 2000);
        REQUIRE_FALSE(loopRunning);
    }
    SECTION("Quieter than the level")
    {
        startVox(fm, status, 1);
        micFor(fm, status, 400, 2000);
    }
    SECTION("TX disabled")
    {
        startVox(fm, status, 9);
        status.txDisable = 1;
        micFor(fm, status, 20000, 2000);
    }
    SECTION("A signal is received")
    {
        startVox(fm, status, 9);
        signal = true;
        micFor(fm, status, 20000, 2000);
        REQUIRE_FALSE(loopRunning);
    }
    SECTION("A beep plays")
    {
        startVox(fm, status, 9);
        beeping = true;
        micFor(fm, status, 20000, 2000);
        REQUIRE_FALSE(loopRunning);
    }
    REQUIRE(status.opStatus == RX);
}

TEST_CASE("A PTT over does not key the VOX after it", "[fm][vox]")
{
    OpMode_FM fm;
    rtxStatus_t status = {};
    startVox(fm, status, 5);
    status.fmTxMcu = 1;
    ptt = true;
    micFor(fm, status, 5000, 1000);
    REQUIRE(status.opStatus == TX);
    ptt = false;
    micFor(fm, status, 5, 1000);
    REQUIRE(status.opStatus == RX);
}

TEST_CASE("After the TX timer the VOX waits for quiet", "[fm][vox]")
{
    OpMode_FM fm;
    rtxStatus_t status = {};
    startVox(fm, status, 5);
    micFor(fm, status, 1000, 200);
    REQUIRE(status.opStatus == TX);

    txTime = 24 * 3600 * 1000; // Past any limit
    micFor(fm, status, 1000, 40);
    REQUIRE(status.opStatus != TX);
    txTime = 0;

    // The noise goes on: no other over
    micFor(fm, status, 1000, 10000);
    REQUIRE(status.opStatus == RX);

    micFor(fm, status, 5, 1500);
    micFor(fm, status, 1000, 200);
    REQUIRE(status.opStatus == TX);
}

TEST_CASE("The PC's PTT sends the PC's audio in FM", "[fm][host]")
{
    OpMode_FM fm;
    rtxStatus_t status = {};
    startVox(fm, status, 0);
    const int before = micRequests;
    int16_t block[HOSTLINK_AUDIO_SAMPLES];

    SECTION("Its frames, silence between them, no microphone")
    {
        hostPtt = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == TX);
        REQUIRE(status.fmTxMcu == 1);
        REQUIRE(micRequests == before);

        hostAudio = true;
        REQUIRE(loopSource(block, HOSTLINK_AUDIO_SAMPLES));
        REQUIRE(block[0] == 1234);
        hostAudio = false;
        REQUIRE(loopSource(block, HOSTLINK_AUDIO_SAMPLES));
        REQUIRE(block[0] == 0);
        REQUIRE(block[HOSTLINK_AUDIO_SAMPLES - 1] == 0);

        hostPtt = false;
        micFor(fm, status, 5, 500);
        REQUIRE(status.opStatus == RX);
        REQUIRE(status.fmTxMcu == 0);
    }

    SECTION("Nothing is sent when it cannot start")
    {
        sourceFails = true;
        hostPtt = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus != TX);
        REQUIRE(micRequests == before);
        sourceFails = false;
        hostPtt = false;
    }

    SECTION("The key at the radio sends the microphone")
    {
        ptt = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == TX);
        REQUIRE(micRequests == before + 1);
        ptt = false;
    }
}

TEST_CASE("PTT is refused on a busy FM channel", "[fm][admit]")
{
    OpMode_FM fm;
    rtxStatus_t status = {};
    startVox(fm, status, 0);
    state.settings.fmAdmit = FM_ADMIT_FREE;
    signal = true;

    SECTION("Always send")
    {
        state.settings.fmAdmit = FM_ADMIT_ALWAYS;
        ptt = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == TX);
    }

    SECTION("Until the PTT is released, and told to the UI")
    {
        ptt = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == RX);
        REQUIRE(status.fmTxRefused == 1);
        // A new configuration clears the status, not the refusal
        status.fmTxRefused = 0;
        signal = false;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == RX);
        REQUIRE(status.fmTxRefused == 1);
        ptt = false;
        micFor(fm, status, 5, 100);
        REQUIRE(status.fmTxRefused == 0);
        ptt = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == TX);
        // A signal does not end our own over
        signal = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == TX);
        ptt = false;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == RX);
    }

    SECTION("PTT toggle does not latch a refused press")
    {
        state.settings.pttToggle = 1;
        ptt = true;
        micFor(fm, status, 5, 100);
        ptt = false;
        signal = false;
        micFor(fm, status, 5, 500);
        REQUIRE(status.opStatus == RX);
        state.settings.pttToggle = 0;
    }

    state.settings.fmAdmit = FM_ADMIT_ALWAYS;
    signal = false;
    ptt = false;
}

TEST_CASE("FM is heard through the filters, or else directly", "[fm][filter]")
{
    resetFakes();
    rtxStatus_t status = {};
    OpMode_FM fm;
    fm.enable();
    fm.update(&status, false); // Off to RX
    signal = true;

    SECTION("No filter on")
    {
        fm.update(&status, false);
        REQUIRE(directOpen);
        REQUIRE_FALSE(filterRunning);

        // Switched on, then off, while a station is heard
        filterWanted = true;
        fm.update(&status, false);
        REQUIRE(filterRunning);
        REQUIRE_FALSE(directOpen);
        REQUIRE(fm.rxSquelchOpen());
        filterWanted = false;
        fm.update(&status, false);
        REQUIRE(directOpen);
        REQUIRE_FALSE(filterRunning);
        REQUIRE(fm.rxSquelchOpen());
    }

    SECTION("The recorder takes the audio")
    {
        filterWanted = true;
        fm.update(&status, false);
        REQUIRE(filterRunning);
        REQUIRE_FALSE(directOpen);

        filterRunning = false;
        fm.update(&status, false);
        REQUIRE(directOpen);
        fm.update(&status, false);
        REQUIRE(directOpen); // Until the squelch opens again

        signal = false;
        fm.update(&status, false);
        REQUIRE_FALSE(directOpen);
        signal = true;
        fm.update(&status, false);
        REQUIRE(filterRunning);
    }

    SECTION("They cannot start")
    {
        filterWanted = true;
        filterFree = false;
        fm.update(&status, false);
        REQUIRE(directOpen);
        REQUIRE(fm.rxSquelchOpen());
    }

    SECTION("Nothing plays after the signal, in TX or in another mode")
    {
        filterWanted = true;
        fm.update(&status, false);
        REQUIRE(filterRunning);

        const int end = GENERATE(0, 1, 2);
        if (end == 0)
            signal = false;
        if (end == 1)
            ptt = true;
        if (end == 2)
            fm.disable();
        else
            fm.update(&status, false);
        REQUIRE_FALSE(filterRunning);
        REQUIRE_FALSE(directOpen);
    }
}

TEST_CASE("FM is heard only after the code", "[fm][codesql]")
{
    OpMode_FM fm;
    rtxStatus_t status = {};
    startVox(fm, status, 0);
    state.settings.codeSql = CODE_SQL_DTMF;
    state.settings.codeSqlHold = CODE_SQL_HOLD_10S;
    state.settings.codeSqlBeep = 1;
    strcpy(state.settings.dtmfCode, "123");
    signal = true;
    codeSquelch_takeCall();

    micFor(fm, status, 5, 500);
    REQUIRE_FALSE(fm.rxSquelchOpen());

    SECTION("Another code")
    {
        codeHeard = "124";
        micFor(fm, status, 5, 100);
        REQUIRE_FALSE(fm.rxSquelchOpen());
    }

    SECTION("The code, then until no signal came for a while")
    {
        codeHeard = "123";
        micFor(fm, status, 5, 100);
        REQUIRE(fm.rxSquelchOpen());
        REQUIRE(codeSquelch_takeCall());
        REQUIRE_FALSE(codeSquelch_takeCall());
        signal = false;
        micFor(fm, status, 5, 5000);
        REQUIRE_FALSE(fm.rxSquelchOpen());
        signal = true;
        micFor(fm, status, 5, 100);
        REQUIRE(fm.rxSquelchOpen());
        signal = false;
        micFor(fm, status, 5, 11000);
        signal = true;
        micFor(fm, status, 5, 100);
        REQUIRE_FALSE(fm.rxSquelchOpen());
    }

    SECTION("The own PTT opens it for the answer")
    {
        ptt = true;
        micFor(fm, status, 5, 100);
        REQUIRE(status.opStatus == TX);
        ptt = false;
        micFor(fm, status, 5, 200);
        REQUIRE(fm.rxSquelchOpen());
        REQUIRE_FALSE(codeSquelch_takeCall());
    }

    state.settings.codeSql = CODE_SQL_OFF;
    codeHeard.clear();
    signal = false;
    ptt = false;
}

TEST_CASE("The LED shows only what a tone squelch lets through", "[fm]")
{
    resetFakes();
    toneHeard = false;
    rtxStatus_t status = {};
    OpMode_FM fm;
    fm.enable();
    fm.update(&status, false); // Off to RX
    signal = true;

    SECTION("No tone squelch: green with a carrier")
    {
        fm.update(&status, false);
        REQUIRE(ledLit[GREEN]);
        REQUIRE_FALSE(ledLit[RED]);
    }

    SECTION("Tone squelch: dark without the tone, both with it")
    {
        status.rxToneEn = 1;
        fm.update(&status, false);
        REQUIRE_FALSE(ledLit[GREEN]);
        REQUIRE_FALSE(ledLit[RED]);

        toneHeard = true;
        fm.update(&status, false);
        REQUIRE(ledLit[GREEN]);
        REQUIRE(ledLit[RED]);
    }

    signal = false;
    toneHeard = false;
    fm.update(&status, false);
    REQUIRE_FALSE(ledLit[GREEN]);
    REQUIRE_FALSE(ledLit[RED]);
}
