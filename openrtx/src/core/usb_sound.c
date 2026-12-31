/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_sound.h"
#include "core/audio_loop.h"
#include "core/audio_rate.h"
#include "core/audio_path.h"
#include "core/state.h"
#include "core/trace.h"
#include "core/recorder.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>

#define RETRY_MS 500      ///< Wait before trying to open the audio loop again.
#define SPK_RETRY_MS 2000 ///< Wait before asking for the speaker again.
#define BLOCKED_MS 1000   ///< Held off this long, the stream shows as blocked.

/*
 * Ring of samples at the capture rate, 8 or 16 kHz: the ring, its target
 * and slack hold the same time, so at 16 kHz they are twice as many
 * samples. head is written by the audio loop's thread only, tail and frac
 * by the USB interrupt only: free running counters, so their difference is
 * the fill. The ring is on the heap once the card was on, and stays there:
 * the interrupt may use it at any time.
 */
static int16_t *ring;
static volatile uint32_t head;
static volatile uint32_t tail;
static volatile uint8_t wantMult =
    1;                   ///< Capture rate / 8 kHz, set by the task.
static uint8_t mult = 1; ///< wantMult as the reader has it, from a reset.
static uint8_t frac;     ///< Position between ring[tail] and the next.
static bool filled;      ///< Up to the target once since the last reset.
static volatile bool resetWanted; ///< Taken by the reader, which owns tail.
static volatile bool streaming;
static volatile uint32_t usbHz = USB_SOUND_RATE_48K; ///< Shown rate, IN.
static size_t packet = USB_SOUND_RATE_48K / 1000;    ///< Samples of 1 ms.

/*
 * The recording stream's hold on the audio loop, shared by the device
 * thread (usbSound_task()) and the rtx thread (a TX of the PC's audio).
 */
static pthread_mutex_t loopMutex = PTHREAD_MUTEX_INITIALIZER;
static bool running;          ///< The loop is ours: recording, speaker or both.
static bool capturing;        ///< The loop has the recording stream's input.
static bool txOwned;          ///< A TX of the PC's audio has it.
static pathId path = -1;      ///< Path of the recording stream.
static pathId spkPath = -1;   ///< Path of the PC's audio to the speaker.
static long long retryAt;     ///< Next try at opening the loop.
static long long spkRetryAt;  ///< Next try at opening the speaker path.
static long long heldOffAt;   ///< Since when the stream is held off, 0: not.
static uint8_t opMode;        ///< enum opmode, from the rtx thread.
static volatile bool blocked; ///< Held off for BLOCKED_MS.

int usbSound_allocate(void)
{
    if (ring == NULL) {
        int16_t *mem = calloc(USB_SOUND_RING * USB_SOUND_RING_MULT_MAX,
                              sizeof(int16_t));
        __atomic_store_n(&ring, mem, __ATOMIC_RELEASE);
    }

    const int ret = usbSound_allocatePlay();
    return (ring == NULL) ? -ENOMEM : ret;
}

bool usbSound_enabled(void)
{
    return state.settings.usbSound != USB_SOUND_OFF;
}

bool usbSound_mic(void)
{
    return state.settings.usbSound == USB_SOUND_MIC;
}

void usbSound_setStreaming(const bool on)
{
    if (on)
        resetWanted = true;
    streaming = on;
}

void usbSound_reset(void)
{
    resetWanted = true;
}

void usbSound_setRate(const uint32_t hz)
{
    wantMult = (hz == AUDIO_RATE_HZ_16K) ? 2 : 1;
    resetWanted = true;
}

void usbSound_push(const int16_t *samples, size_t count)
{
    uint32_t h = head;
    const uint32_t size = USB_SOUND_RING * wantMult;

    if (ring == NULL)
        return;

    for (size_t i = 0; i < count; i++) {
        if ((h - tail) >= size)
            break;
        ring[h % size] = samples[i];
        h++;
    }

    // The samples first, then the index the reader goes by
    __sync_synchronize();
    head = h;
}

/*
 * Packet length that steers the fill towards the target: one sample more
 * drains the ring a little faster, one less lets it fill.
 */
static size_t packetLength(const uint32_t fill)
{
    const uint32_t target = USB_SOUND_TARGET * mult;
    const uint32_t slack = USB_SOUND_SLACK * mult;

    if (fill > (target + slack))
        return packet + 1;
    if (fill < (target - slack))
        return packet - 1;
    return packet;
}

static size_t silence(int16_t *out)
{
    for (size_t i = 0; i < packet; i++)
        out[i] = 0;
    return packet;
}

uint32_t usbSound_inHz(void)
{
    if (state.settings.usbSound48k)
        return USB_SOUND_RATE_48K;

    return audioRate_hzOf(state.settings.audioRate);
}

uint32_t usbSound_outHz(void)
{
    return state.settings.usbSound48k ? USB_SOUND_RATE_48K : AUDIO_RATE_HZ_8K;
}

void usbSound_setUsbRates(const uint32_t inHz, const uint32_t outHz)
{
    usbHz = inHz;
    resetWanted = true;
    usbSound_setPlayRate(outHz);
}

size_t usbSound_packet(int16_t *out)
{
    if (resetWanted) {
        resetWanted = false;
        mult = wantMult;
        packet = usbHz / 1000;
        tail = head;
        frac = 0;
        filled = false;
    }

    const uint32_t size = USB_SOUND_RING * mult;
    // Samples per ring sample: 1 at the capture rate; never 0, should the
    // capture rate outrun the shown one until the card is shown again
    const uint32_t ratio = usbHz / (AUDIO_RATE_HZ_8K * mult);
    const uint32_t upsample = (ratio != 0) ? ratio : 1;
    const uint32_t fill = head - tail;

    if ((filled == false) && (fill >= (USB_SOUND_TARGET * mult)))
        filled = true;

    // The last sample of the packet sits between two ring samples
    const size_t len = packetLength(fill);
    const uint32_t need = ((frac + len - 1) / upsample) + 2;
    if ((filled == false) || (fill < need)) {
        filled = false;
        return silence(out);
    }

    __sync_synchronize();
    uint32_t t = tail;
    for (size_t i = 0; i < len; i++) {
        const int32_t a = ring[t % size];
        const int32_t b = ring[(t + 1) % size];
        out[i] = (int16_t)(a + (((b - a) * frac) / upsample));

        frac++;
        if (frac == upsample) {
            frac = 0;
            t++;
        }
    }
    tail = t;

    return len;
}

/*
 * Tap of the audio loop: 20 ms blocks at the capture rate.
 */
static void take(const int16_t *samples, size_t count)
{
    usbSound_push(samples, count);
}

/*
 * A recording, a memo, a playback or a send the user started takes the
 * audio paths first; the PC hears silence meanwhile. Auto recording does
 * not: it would cut the stream at every signal.
 */
static bool recorderBusy(void)
{
    struct recorderStatus st;

    recorder_getStatus(&st);
    if ((st.state == RECORDER_PLAYING) || (st.state == RECORDER_SENDING))
        return true;

    return (st.flags & (RECORDER_FLAG_MANUAL | RECORDER_FLAG_MEMO)) != 0;
}

/*
 * The PC's audio goes to the speaker while it plays, the radio receives
 * and usb_sound_spk is on. Its path has the lowest priority: received
 * audio, voice prompts and a playback take the speaker from it.
 */
static bool speakerWanted(void)
{
    return state.settings.usbSoundSpk && usbSound_enabled()
        && usbSound_playing() && !rtx_isTransmitting() && !recorderBusy();
}

static void releaseSpeaker(void)
{
    audioLoop_setOutput(AUDIO_LOOP_USB_SOUND, -1);
    audioPath_release(spkPath);
    spkPath = -1;
}

/*
 * The speaker path, its request repeated only every SPK_RETRY_MS while
 * the speaker is busy: each request is traced.
 */
static bool requestSpeaker(const long long now)
{
    if (now < spkRetryAt)
        return false;

    spkRetryAt = now + SPK_RETRY_MS;
    spkPath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_BEEP);
    return spkPath >= 0;
}

static void stopCapture(const long long now)
{
    audioLoop_stop(AUDIO_LOOP_USB_SOUND);
    audioPath_release(path);
    path = -1;
    audioPath_release(spkPath);
    spkPath = -1;
    running = false;
    retryAt = now + RETRY_MS;
    trace_event("usb sound off");
}

static void startCapture(const long long now)
{
    retryAt = now + RETRY_MS;
    const enum AudioSource src = usbSound_mic() ? SOURCE_MIC : SOURCE_RTX;
    path = audioPath_request(src, SINK_MCU, PRIO_RX);
    if (path < 0) {
        // Each request is traced
        retryAt = now + SPK_RETRY_MS;
        return;
    }

    // The ring and the loop follow the audio_rate setting as the stream starts
    const uint32_t rate = audioRate_hzOf(state.settings.audioRate);
    usbSound_setRate(rate);
    if (audioLoop_startDuplex(AUDIO_LOOP_USB_SOUND, path, rate, take,
                              usbSound_txSamples)
        != 0) {
        audioPath_release(path);
        path = -1;
        return;
    }

    running = true;
    capturing = true;
    trace_event("usb sound on, src %u", (unsigned)src);
}

/*
 * Without the recording stream, a loop of the PC's audio to the speaker
 * alone; it ends when its path is taken, and is tried again later.
 */
static void startSpeaker(const long long now)
{
    if (!requestSpeaker(now))
        return;

    if (audioLoop_startSource(AUDIO_LOOP_USB_SOUND, spkPath, AUDIO_RATE_HZ_8K,
                              usbSound_txSamples)
        != 0) {
        audioPath_release(spkPath);
        spkPath = -1;
        return;
    }

    running = true;
    capturing = false;
    trace_event("usb sound to speaker");
}

/*
 * The recording stream runs: add or remove its speaker output.
 */
static void followSpeaker(const bool spk, const long long now)
{
    if (!spk && (spkPath >= 0))
        releaseSpeaker();
    else if (spk && (spkPath < 0) && requestSpeaker(now))
        audioLoop_setOutput(AUDIO_LOOP_USB_SOUND, spkPath);
}

/*
 * The mode decodes the received audio itself.
 */
static bool modeTakesAudio(void)
{
    switch (opMode) {
        case OPMODE_M17:
        case OPMODE_YSF:
        case OPMODE_NXDN:
        case OPMODE_DSTAR:
        case OPMODE_P25:
        case OPMODE_SONDE:
            return true;
#ifdef CONFIG_OOK_RX
        case OPMODE_OOK:
            return state.settings.ookRx != 0;
#endif
#ifdef CONFIG_SSTV_RX
        case OPMODE_SSTV:
            return true;
#endif
#ifdef CONFIG_DATA_RX
        case OPMODE_RTTY:
        case OPMODE_POCSAG:
        case OPMODE_APRS:
            return true;
        case OPMODE_CW:
            return state.settings.cw_keying == CW_KEYING_AUDIO;
#endif
        default:
            return false;
    }
}

/*
 * Note since when the PC wants the audio and does not get it.
 */
static void followBlocked(const bool heldOff, const long long now)
{
    if (!heldOff) {
        heldOffAt = 0;
        blocked = false;
        return;
    }

    if (heldOffAt == 0)
        heldOffAt = now;
    blocked = (now - heldOffAt) >= BLOCKED_MS;
}

bool usbSound_blocked(void)
{
    return blocked;
}

void usbSound_task(void)
{
    const long long now = getTick();
    const bool asked = streaming && usbSound_enabled() && !recorderBusy();
    const bool want = asked && !modeTakesAudio();
    const bool spk = speakerWanted();

    if (usbSound_enabled())
        usbSound_allocate();

    pthread_mutex_lock(&loopMutex);
    if (txOwned) {
        // The TX has the loop
    } else if (running) {
        // Closed by the PC, the loop ended as its path was taken, or the
        // recording stream came or went under the speaker's loop
        if (!audioLoop_running(AUDIO_LOOP_USB_SOUND) || (want != capturing)
            || (!want && !spk))
            stopCapture(now);
        else if (capturing)
            followSpeaker(spk, now);
    } else if ((now >= retryAt) && !audioLoop_busy()) {
        // The loop serves one user: the recorder may hold it
        if (want)
            startCapture(now);
        else if (spk)
            startSpeaker(now);
    }
    followBlocked(asked && !txOwned && !(running && capturing), now);
    pthread_mutex_unlock(&loopMutex);
}

void usbSound_setMode(const uint8_t mode)
{
    pthread_mutex_lock(&loopMutex);
    opMode = mode;
    if (running && capturing && modeTakesAudio())
        stopCapture(getTick());
    pthread_mutex_unlock(&loopMutex);
}

bool usbSound_takeLoop(void)
{
    if (!usbSound_enabled() || !usbSound_playing())
        return false;

    pthread_mutex_lock(&loopMutex);
    if (running)
        stopCapture(getTick());
    txOwned = true;
    pthread_mutex_unlock(&loopMutex);

    return true;
}

void usbSound_giveLoop(void)
{
    pthread_mutex_lock(&loopMutex);
    txOwned = false;
    pthread_mutex_unlock(&loopMutex);
}
