/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/fm_rxid.h"

#include <cstring>
#include <memory>
#include <new>
#include <pthread.h>

#include "core/DtmfDecoder.hpp"
#include "core/SelcallDecoder.hpp"
#include "core/audio_loop.h"
#include "core/audio_path.h"
#include "core/audio_rate.h"
#include "core/audio_spectrum.h"
#include "protocols/data/DscDecoder.hpp"
#include "protocols/data/MskIdDecoder.hpp"
#include "protocols/data/SameDecoder.hpp"
#include "protocols/data/same.h"

static_assert(MskIdDecoder::ID_BYTES <= FM_RXID_BYTES, "ID too long");
static_assert(DSC_ID_SIZE <= FM_RXID_BYTES, "ship ID too long");
static_assert(DtmfDecoder::DIGITS_MAX < FM_RXID_BYTES, "too many digits");

#define RETRY_MS 2000 ///< Time between two tries to get the audio.

/*
 * The decoders, heardId, alertHeard and callHeard are shared with the audio
 * loop thread, under mutex; the rest is of the rtx thread.
 */
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static std::unique_ptr<SelcallDecoder> toneDecoder;
static std::unique_ptr<MskIdDecoder> dataDecoder;
static std::unique_ptr<SameDecoder> alertDecoder;
static std::unique_ptr<DscDecoder> marineDecoder;
static std::unique_ptr<DtmfDecoder> dtmfDecoder;
static char heardCode[FM_RXID_BYTES]; ///< ID or digits not taken yet, or "".
static bool codeIsTones;              ///< heardCode is a 5-tone ID.
static char heardId[FM_RXID_BYTES];
static bool alertHeard; ///< The alert decoder has a new header.
static bool callHeard;  ///< The marine decoder has a new call.
static bool emergencyHeard; ///< An MDC1200 emergency not taken yet.

static char shownId[FM_RXID_BYTES];
static uint8_t runningTones = SELCALL_OFF;   ///< Standard of the decoder.
static uint8_t runningData = FM_DATA_ID_OFF; ///< IDs of the other decoder.
static uint8_t runningAlerts = SAME_RX_OFF;  ///< Alerts looked for.
static uint8_t runningMarine = MARINE_RX_OFF; ///< Data of ships looked for.
static bool runningDtmf;                     ///< DTMF digits looked for.
static bool runningSpectrum;                 ///< The spectrum is shown.
static pathId path = -1;
static uint32_t openedAt;                    ///< Last try to get the audio.
static uint32_t signalAt;                    ///< Last signal, or ID.
static bool tried;                           ///< openedAt is valid.

static void setCode(const char *code, const bool tones)
{
    strncpy(heardId, code, sizeof(heardId) - 1);
    strncpy(heardCode, code, sizeof(heardCode) - 1);
    codeIsTones = tones;
}

/*
 * A ship: its number after an over, or a call.
 */
static void takeShip(const struct dscCall &call)
{
    if (call.format == DSC_FORMAT_ATIS)
        strncpy(heardId, call.self, sizeof(heardId) - 1);
    else
        callHeard = true;
}

/*
 * Samples at 8 kHz to the decoders that are on, under mutex.
 */
static void decode(const int16_t *samples, const size_t count)
{
    if ((toneDecoder != nullptr) && toneDecoder->update(samples, count))
        setCode(toneDecoder->id(), true);
    if ((dtmfDecoder != nullptr) && dtmfDecoder->update(samples, count))
        setCode(dtmfDecoder->digits(), false);
    if ((dataDecoder != nullptr) && dataDecoder->update(samples, count)) {
        strncpy(heardId, dataDecoder->id(), sizeof(heardId) - 1);
        emergencyHeard |= dataDecoder->isEmergency();
    }
    if ((alertDecoder != nullptr) && alertDecoder->update(samples, count))
        alertHeard = true;
    if ((marineDecoder != nullptr) && marineDecoder->update(samples, count))
        takeShip(marineDecoder->call());
}

/*
 * A block of received audio, from the thread of the audio loop. At 16 kHz
 * two samples make one; the data is far below the images.
 */
static void listen(const int16_t *samples, size_t count)
{
    audioSpectrum_feed(samples, count,
                       (count > AUDIO_LOOP_SAMPLES) ? AUDIO_RATE_HZ_16K :
                                                      AUDIO_RATE_HZ_8K);

    pthread_mutex_lock(&mutex);
    if (count > AUDIO_LOOP_SAMPLES) {
        for (size_t i = 0; (i + 1) < count; i += 2) {
            const int16_t sample = (samples[i] + samples[i + 1]) / 2;
            decode(&sample, 1);
        }
    } else {
        decode(samples, count);
    }
    pthread_mutex_unlock(&mutex);
}

static void closeAudio(void)
{
    if (path < 0)
        return;

    audioLoop_stop(AUDIO_LOOP_FM_RX);
    audioPath_release(path);
    path = -1;
}

/*
 * The lowest priority: whoever wants the received audio takes it.
 */
static void openAudio(const uint32_t now)
{
    // The VOX listens while there is nothing to receive, and stops by itself
    if (audioLoop_running(AUDIO_LOOP_MIC_VOX))
        return;
    // The voice filters: listen() hears what they receive
    if (audioLoop_running(AUDIO_LOOP_FM_FILTER))
        return;
    if (tried && ((now - openedAt) < RETRY_MS))
        return;

    tried = true;
    openedAt = now;
    if (audioLoop_busy())
        return;

    path = audioPath_request(SOURCE_RTX, SINK_MCU, PRIO_BEEP);
    if (path < 0)
        return;

    if (audioLoop_start(AUDIO_LOOP_FM_RX, path, -1, AUDIO_RATE_HZ_8K, NULL)
        != 0)
        closeAudio();
}

static bool isRunning(void)
{
    return (runningTones != SELCALL_OFF) || (runningData != FM_DATA_ID_OFF)
        || (runningAlerts != SAME_RX_OFF) || (runningMarine != MARINE_RX_OFF)
        || runningDtmf || runningSpectrum;
}

/*
 * Without memory for a decoder it is as if switched off, until the settings
 * or the mode change.
 */
static void start(const uint8_t standard, const uint8_t dataId,
                  const uint8_t alerts, const uint8_t marine,
                  const bool dtmf)
{
    pthread_mutex_lock(&mutex);
    if (standard != SELCALL_OFF)
        toneDecoder.reset(new (std::nothrow) SelcallDecoder(standard));
    if (dataId != FM_DATA_ID_OFF)
        dataDecoder.reset(new (std::nothrow) MskIdDecoder(
            dataId != FM_DATA_ID_FLEETSYNC, dataId != FM_DATA_ID_MDC1200));
    if (alerts != SAME_RX_OFF)
        alertDecoder.reset(new (std::nothrow) SameDecoder());
    if (marine != MARINE_RX_OFF)
        marineDecoder.reset(new (std::nothrow) DscDecoder(
            marine != MARINE_RX_ATIS, marine != MARINE_RX_DSC));
    if (dtmf)
        dtmfDecoder.reset(new (std::nothrow) DtmfDecoder());
    pthread_mutex_unlock(&mutex);

    runningTones = standard;
    runningData = dataId;
    runningAlerts = alerts;
    runningMarine = marine;
    runningDtmf = dtmf;
    runningSpectrum = audioSpectrum_isOpen();
    audioLoop_setListener(listen);
}

void fmRxId_pause(void)
{
    if (path < 0)
        return;

    closeAudio();
    tried = false;
}

void fmRxId_update(const uint8_t standard, const uint8_t dataId,
                   const uint8_t alerts, const uint8_t marine,
                   const bool dtmf, const bool signal, const uint32_t now)
{
    uint8_t tones = SELCALL_OFF;
    if (standard < SELCALL_COUNT)
        tones = standard;
    const bool spectrum = audioSpectrum_isOpen();

    if ((tones != runningTones) || (dataId != runningData)
        || (alerts != runningAlerts) || (marine != runningMarine)
        || (dtmf != runningDtmf)
        || (spectrum != runningSpectrum))
        fmRxId_stop();
    if ((tones == SELCALL_OFF) && (dataId == FM_DATA_ID_OFF)
        && (alerts == SAME_RX_OFF) && (marine == MARINE_RX_OFF) && !dtmf
        && !spectrum)
        return;
    if (!isRunning())
        start(tones, dataId, alerts, marine, dtmf);

    if ((path >= 0) && !audioLoop_running(AUDIO_LOOP_FM_RX))
        closeAudio();
    if (path < 0)
        openAudio(now);

    // An ID lasts for its over and some time after, not into the next over
    const uint32_t quiet = now - signalAt;
    if ((signal && (quiet > FM_RXID_GAP_MS)) || (quiet > FM_RXID_SHOW_MS))
        shownId[0] = '\0';
    if (signal)
        signalAt = now;

    pthread_mutex_lock(&mutex);
    if (heardId[0] != '\0') {
        // The ID at the end of an over does not hide its emergency
        const size_t length = strlen(heardId);
        if ((strncmp(shownId, heardId, length) != 0)
            || (shownId[length] != ' '))
            memcpy(shownId, heardId, sizeof(shownId));
        heardId[0] = '\0';
        signalAt = now;
    }
    pthread_mutex_unlock(&mutex);
}

void fmRxId_stop(void)
{
    if (!isRunning())
        return;

    audioLoop_setListener(NULL);
    closeAudio();

    pthread_mutex_lock(&mutex);
    toneDecoder.reset();
    dataDecoder.reset();
    alertDecoder.reset();
    marineDecoder.reset();
    dtmfDecoder.reset();
    heardCode[0] = '\0';
    heardId[0] = '\0';
    alertHeard = false;
    callHeard = false;
    emergencyHeard = false;
    pthread_mutex_unlock(&mutex);

    shownId[0] = '\0';
    runningTones = SELCALL_OFF;
    runningData = FM_DATA_ID_OFF;
    runningAlerts = SAME_RX_OFF;
    runningMarine = MARINE_RX_OFF;
    runningDtmf = false;
    runningSpectrum = false;
    tried = false;
}

void fmRxId_get(char id[FM_RXID_BYTES])
{
    memcpy(id, shownId, sizeof(shownId));
}

bool fmRxId_takeCode(char id[FM_RXID_BYTES], bool *tones)
{
    pthread_mutex_lock(&mutex);
    memcpy(id, heardCode, sizeof(heardCode));
    *tones = codeIsTones;
    heardCode[0] = '\0';
    pthread_mutex_unlock(&mutex);

    return id[0] != '\0';
}

bool fmRxId_takeAlert(const char *places, char *text, const size_t size,
                      char *sender, const size_t senderSize)
{
    static constexpr char UNSURE[] = "? ";
    struct sameAlert alert;
    bool taken = false;

    pthread_mutex_lock(&mutex);
    if (alertHeard && (same_parse(alertDecoder->header(), &alert) > 0)
        && ((runningAlerts == SAME_RX_ALL) || !same_isTest(alert.event))
        && (!alertDecoder->isSure() || same_isFor(&alert, places))) {
        const size_t mark = alertDecoder->isSure() ? 0 : sizeof(UNSURE) - 1;

        memcpy(text, UNSURE, mark);
        same_describe(&alert, text + mark, size - mark);
        strncpy(sender, alert.sender, senderSize - 1);
        sender[senderSize - 1] = '\0';
        taken = true;
    }
    alertHeard = false;
    pthread_mutex_unlock(&mutex);

    return taken;
}

bool fmRxId_takeCall(struct dscCall *call)
{
    pthread_mutex_lock(&mutex);
    const bool taken = callHeard;
    if (taken)
        *call = marineDecoder->call();
    callHeard = false;
    pthread_mutex_unlock(&mutex);

    return taken;
}

bool fmRxId_takeEmergency(void)
{
    pthread_mutex_lock(&mutex);
    const bool taken = emergencyHeard;
    emergencyHeard = false;
    pthread_mutex_unlock(&mutex);

    return taken;
}
