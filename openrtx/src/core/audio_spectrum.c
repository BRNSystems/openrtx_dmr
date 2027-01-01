/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/audio_spectrum.h"
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define TWO_PI 6.28318531f
#define PEAK_FALL 1  ///< dB per block.
#define LOWEST_BIN 2 ///< Below it is the offset of the converter.
/// Of a bin for a sine of full scale: half the samples, half by the window.
#define FULL_SCALE (32768.0f * (SPECTRUM_SAMPLES / 4))

#define GATE_SAMPLES SPECTRUM_RATE ///< The tone is counted this long.
#define TONE_LEVEL_MIN 300         ///< Peak below which nothing is counted.
#define TONE_SWING 4 ///< Part of the peak a period has to pass below 0.

/**
 * Counts the periods of a tone between the first and the last rise through
 * zero within a gate.
 */
struct toneCounter {
    float first;      ///< Time of the first rise, samples.
    float last;       ///< Time of the last one.
    uint32_t tone;    ///< Result of the last gate, tenths of Hz.
    uint16_t at;      ///< Samples of this gate.
    uint16_t rises;   ///< Found in it.
    int16_t before;   ///< Sample before this one.
    int16_t peak;     ///< Highest of this gate.
    int16_t lastPeak; ///< Of the gate before.
    bool armed;       ///< It was low enough: the next rise counts.
};

/**
 * The work, on the heap while it is open.
 */
struct spectrumWork {
    struct toneCounter counter;
    float re[SPECTRUM_SAMPLES];
    float im[SPECTRUM_SAMPLES];
    float cosine[SPECTRUM_BINS]; ///< Of half a turn.
    float sine[SPECTRUM_BINS];
    int16_t samples[SPECTRUM_SAMPLES];
    size_t count; ///< Samples taken, full: not used yet.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER; ///< Of work.
static struct spectrumWork *work;

int audioSpectrum_open(void)
{
    struct spectrumWork *w = malloc(sizeof(*w));
    if (w == NULL)
        return -ENOMEM;

    w->count = 0;
    memset(&w->counter, 0, sizeof(w->counter));
    for (size_t i = 0; i < SPECTRUM_BINS; i++) {
        const float angle = (TWO_PI * (float)i) / SPECTRUM_SAMPLES;
        w->cosine[i] = cosf(angle);
        w->sine[i] = sinf(angle);
    }

    audioSpectrum_close();
    pthread_mutex_lock(&mutex);
    work = w;
    pthread_mutex_unlock(&mutex);
    return 0;
}

void audioSpectrum_close(void)
{
    pthread_mutex_lock(&mutex);
    free(work);
    work = NULL;
    pthread_mutex_unlock(&mutex);
}

bool audioSpectrum_isOpen(void)
{
    pthread_mutex_lock(&mutex);
    const bool open = (work != NULL);
    pthread_mutex_unlock(&mutex);

    return open;
}

/*
 * The mean of a few samples makes one of a lower rate.
 */
static int16_t meanOf(const int16_t *samples, const size_t count)
{
    int32_t sum = 0;

    for (size_t i = 0; i < count; i++)
        sum += samples[i];

    return (int16_t)(sum / (int32_t)count);
}

static void endGate(struct toneCounter *t)
{
    t->tone = 0;
    if ((t->rises >= 2) && (t->peak >= TONE_LEVEL_MIN))
        t->tone = (uint32_t)((((float)(t->rises - 1) * 10 * SPECTRUM_RATE)
                              / (t->last - t->first))
                             + 0.5f);
    t->lastPeak = t->peak;
    t->peak = 0;
    t->rises = 0;
    t->at = 0;
}

/*
 * Count a sample. Small wiggles around zero are no periods: the signal has
 * to go well below it first.
 */
static void countTone(struct toneCounter *t, const int16_t sample)
{
    if (sample > t->peak)
        t->peak = sample;
    if (sample < -(t->lastPeak / TONE_SWING))
        t->armed = true;

    if (t->armed && (t->before < 0) && (sample >= 0)) {
        // Where between the two samples it went through zero
        const float part = (float)-t->before / (float)(sample - t->before);
        t->last = (float)t->at + part;
        if (t->rises == 0)
            t->first = t->last;
        t->rises++;
        t->armed = false;
    }

    t->before = sample;
    if (++t->at >= GATE_SAMPLES)
        endGate(t);
}

void audioSpectrum_feed(const int16_t *samples, const size_t count,
                        const uint32_t rate)
{
    const size_t step = rate / SPECTRUM_RATE;

    pthread_mutex_lock(&mutex);
    for (size_t i = 0; (work != NULL) && ((i + step) <= count); i += step) {
        const int16_t sample = meanOf(samples + i, step);
        countTone(&work->counter, sample);
        if (work->count < SPECTRUM_SAMPLES)
            work->samples[work->count++] = sample;
    }
    pthread_mutex_unlock(&mutex);
}

/*
 * Put the block in the order the transform needs, with a Hann window.
 */
static void loadBlock(struct spectrumWork *w)
{
    size_t to = 0;

    for (size_t i = 0; i < SPECTRUM_SAMPLES; i++) {
        const float c = (i < SPECTRUM_BINS) ? w->cosine[i] :
                                              -w->cosine[i - SPECTRUM_BINS];
        w->re[to] = (float)w->samples[i] * (0.5f - (0.5f * c));
        w->im[to] = 0.0f;

        // Count on with the bits mirrored
        size_t bit = SPECTRUM_SAMPLES / 2;
        while ((to & bit) != 0) {
            to ^= bit;
            bit >>= 1;
        }
        to |= bit;
    }
}

/*
 * The transform of Cooley and Tukey, radix 2, in place.
 */
static void transform(struct spectrumWork *w)
{
    for (size_t half = 1; half < SPECTRUM_SAMPLES; half *= 2) {
        const size_t step = SPECTRUM_BINS / half;
        for (size_t k = 0; k < half; k++) {
            const float c = w->cosine[k * step];
            const float s = w->sine[k * step];
            for (size_t a = k; a < SPECTRUM_SAMPLES; a += 2 * half) {
                const size_t b = a + half;
                const float re = (w->re[b] * c) + (w->im[b] * s);
                const float im = (w->im[b] * c) - (w->re[b] * s);
                w->re[b] = w->re[a] - re;
                w->im[b] = w->im[a] - im;
                w->re[a] += re;
                w->im[a] += im;
            }
        }
    }
}

/*
 * Level of a bin, dB.
 */
static float binLevel(const struct spectrumWork *w, const size_t bin)
{
    static const float scale = 1.0f / (FULL_SCALE * FULL_SCALE);
    const float power = ((w->re[bin] * w->re[bin]) + (w->im[bin] * w->im[bin]))
                      * scale;
    const float db = 10.0f * log10f(power + 1e-12f);

    if (db < SPECTRUM_FLOOR)
        return SPECTRUM_FLOOR;

    return (db > 0.0f) ? 0.0f : db;
}

/*
 * Frequency of the strongest bin, between the bins by a parabola through its
 * neighbours.
 */
static uint16_t findStrongest(const struct spectrumWork *w)
{
    size_t best = LOWEST_BIN;

    for (size_t i = LOWEST_BIN; i < (SPECTRUM_BINS - 1); i++) {
        if (binLevel(w, i) > binLevel(w, best))
            best = i;
    }

    const float low = binLevel(w, best - 1);
    const float mid = binLevel(w, best);
    const float high = binLevel(w, best + 1);
    const float bend = low - (2.0f * mid) + high;
    const float offset = (bend < 0.0f) ? ((0.5f * (low - high)) / bend) : 0.0f;

    return (uint16_t)((((float)best + offset) * SPECTRUM_RATE)
                          / SPECTRUM_SAMPLES
                      + 0.5f);
}

bool audioSpectrum_update(struct audioSpectrum *spectrum)
{
    // Only this thread frees the work: no lock while it computes
    pthread_mutex_lock(&mutex);
    struct spectrumWork *w = work;
    const bool ready = (w != NULL) && (w->count == SPECTRUM_SAMPLES);
    pthread_mutex_unlock(&mutex);

    if (!ready)
        return false;

    const bool first = (spectrum->strongest == 0);
    loadBlock(w);
    memcpy(spectrum->wave, w->samples, sizeof(spectrum->wave));
    pthread_mutex_lock(&mutex);
    spectrum->tone = w->counter.tone;
    w->count = 0;
    pthread_mutex_unlock(&mutex);

    transform(w);
    for (size_t i = 0; i < SPECTRUM_BINS; i++) {
        const int8_t level = (int8_t)binLevel(w, i);
        const int8_t held = (int8_t)(spectrum->peak[i] - PEAK_FALL);
        spectrum->level[i] = level;
        spectrum->peak[i] = (first || (level > held)) ? level : held;
    }
    spectrum->strongest = findStrongest(w);

    return true;
}
