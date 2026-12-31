/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ook_rx.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/utils.h"
#include "protocols/data/ook.h"
#include "protocols/data/ook_decoders.h"

#define MESSAGE_MARKS_MIN 8  ///< Fewer are no message.
#define FRAME_MARKS_MIN 12   ///< Fewer are no unknown frame worth keeping.
#define UNKNOWN_SHORTEST 220 ///< Marks of an unknown frame, us.
#define FRAME_END_US 8000    ///< No bits are in a pause as long as this.
#define SAME_LENGTH 50       ///< Frames alike: apart by a share of 1/50.
#define TIME_LIMIT 32000     ///< Largest time kept, us.
#define KEEP (OOK_TRAIN_MAX * 3 / 4) ///< History left when it gets full.

static bool (*const decoders[])(const struct ookTrain *,
                                struct ookMessage *) = {
    // Those with a checksum first: the 00592TXR has the bits of a KeeLoq
    ookOregon_decode,   ookF007th_decode,     ookWh2_decode,
    ookLacrosse_decode, ookAcurite_decode,    ookSl109_decode,
    ookKeeloq_decode,   ookNexus_decode,      ookIntertechno_decode,
    ookRemote_decode,   ookManchester_decode,
};

static const char *const kindNames[OOK_KIND_NUM] = {
    [OOK_KIND_UNKNOWN] = "Unknown",
    [OOK_KIND_REMOTE] = "Remote",
    [OOK_KIND_ROLLING] = "Rolling code",
    [OOK_KIND_NEXUS] = "Nexus",
    [OOK_KIND_LACROSSE] = "LaCrosse",
    [OOK_KIND_OREGON] = "Oregon",
    [OOK_KIND_WH2] = "WH2",
    [OOK_KIND_SL109] = "SL-109H",
    [OOK_KIND_ACURITE] = "AcuRite",
    [OOK_KIND_F007TH] = "F007TH",
};

static const char *const remoteNames[OOK_PROTOCOL_COUNT] = {
    [OOK_PROTOCOL_PT2262] = "PT2262",
    [OOK_PROTOCOL_EV1527] = "EV1527",
    [OOK_PROTOCOL_RCSWITCH] = "rc-switch",
    [OOK_PROTOCOL_INTERTECHNO] = "Intertechno",
    [OOK_PROTOCOL_MANCHESTER] = "Manchester",
};

bool ookDecode(const struct ookTrain *train, struct ookMessage *message)
{
    for (size_t i = 0; i < ARRAY_SIZE(decoders); i++) {
        memset(message, 0, sizeof(*message));
        message->humidity = OOK_NO_HUMIDITY;
        if (decoders[i](train, message))
            return true;
    }

    return false;
}

bool ookMessage_sameDevice(const struct ookMessage *a,
                           const struct ookMessage *b)
{
    return (a->kind == b->kind) && (a->id == b->id)
        && (a->channel == b->channel) && (a->protocol == b->protocol)
        && (a->argument == b->argument) && (a->extra == b->extra);
}

/*
 * A message without a strong checksum counts once it came twice.
 */
static bool confirmed(struct ookCollector *c, const uint32_t tick,
                      const struct ookMessage *m)
{
    if ((m->flags & OOK_VERIFIED) != 0)
        return true;

    for (size_t i = 0; i < OOK_CANDIDATES; i++) {
        const struct ookMessage *seen = &c->candidate[i];

        if ((seen->kind != OOK_KIND_UNKNOWN)
            && ((tick - c->candidateTick[i]) <= OOK_REPEAT_MS)
            && ookMessage_sameDevice(seen, m)
            && (seen->temperature == m->temperature)
            && (seen->humidity == m->humidity))
            return true;
    }

    c->candidate[c->next] = *m;
    c->candidateTick[c->next] = tick;
    c->next = (c->next + 1U) % OOK_CANDIDATES;
    return false;
}

/*
 * Sum of two times of the same sign.
 */
static int16_t longer(const int16_t a, const int16_t b)
{
    const int32_t sum = (int32_t)a + b;

    if (sum > TIME_LIMIT)
        return TIME_LIMIT;
    if (sum < -TIME_LIMIT)
        return -TIME_LIMIT;
    return (int16_t)sum;
}

/*
 * Put a time in the history.
 */
static void append(struct ookCollector *c, const int16_t time)
{
    int16_t *last = &c->times[(c->count > 0) ? (c->count - 1U) : 0U];

    if ((c->count > 0) && ((*last > 0) == (time > 0))) {
        *last = longer(*last, time);
        return;
    }

    if (c->count == OOK_TRAIN_MAX) {
        memmove(c->times, &c->times[OOK_TRAIN_MAX - KEEP],
                KEEP * sizeof(c->times[0]));
        c->count = KEEP;
    }
    c->times[c->count] = time;
    c->count++;
}

/*
 * Frame at the end of a train, without the pause before it: one about as
 * long as that at the end. Some have their bits in long pauses.
 */
static struct ookTrain lastFrame(const int16_t *times, const size_t count)
{
    size_t first = count - 1U;
    int32_t pause = times[first] * 3 / 4;

    if (pause > -OOK_TRAIN_END_US)
        pause = -OOK_TRAIN_END_US;
    if (pause < -FRAME_END_US)
        pause = -FRAME_END_US;
    while ((first > 0) && (times[first - 1U] > pause))
        first--;

    const struct ookTrain frame = {
        .times = &times[first],
        .count = count - first,
    };
    return frame;
}

struct ookTrain ookCollector_frame(const struct ookCollector *c)
{
    return lastFrame(c->clean, c->cleanCount);
}

/*
 * Copy the history without the marks that are too short: noise in a pause
 * passes for a carrier now and then, but not for long.
 */
static void cleanTimes(struct ookCollector *c, const int16_t shortest)
{
    size_t n = 0;

    for (size_t i = 0; i < c->count; i++) {
        const int16_t time = c->times[i];
        const bool noise = (time > 0) && (time < shortest);

        if ((n > 0) && (noise || (time < 0)) && (c->clean[n - 1U] < 0))
            c->clean[n - 1U] = longer(c->clean[n - 1U], noise ? -time : time);
        else
            c->clean[n++] = noise ? -time : time;
    }
    c->cleanCount = n;
}

/*
 * Whether an unknown frame looks like the one before.
 */
static bool cameTwice(struct ookCollector *c)
{
    const struct ookTrain frame = ookCollector_frame(c);
    const uint32_t before = c->frameLength;
    const size_t count = c->frameCount;
    uint32_t length = 0;

    if (frame.count < (2U * FRAME_MARKS_MIN))
        return false;

    for (size_t i = 0; i < (frame.count - 1U); i++)
        length += abs(frame.times[i]);
    c->frameLength = length;
    c->frameCount = frame.count;

    const uint32_t apart = (length > before) ? (length - before) :
                                               (before - length);
    return (count == frame.count) && (apart <= (length / SAME_LENGTH));
}

/*
 * The shortest mark of a frame is not known: try with more and more of the
 * short ones taken for noise.
 */
static enum ookFound look(struct ookCollector *c, const uint32_t tick,
                          struct ookMessage *message)
{
    static const int16_t shortest[] = { 0, 130, 220, 320 };

    if (lastFrame(c->times, c->count).count < (2U * MESSAGE_MARKS_MIN))
        return OOK_FOUND_NONE;

    for (size_t i = 0; i < ARRAY_SIZE(shortest); i++) {
        cleanTimes(c, shortest[i]);
        const struct ookTrain train = { c->clean, c->cleanCount };

        if (ookDecode(&train, message))
            return confirmed(c, tick, message) ? OOK_FOUND_MESSAGE :
                                                 OOK_FOUND_NONE;
    }

    cleanTimes(c, UNKNOWN_SHORTEST);
    return cameTwice(c) ? OOK_FOUND_FRAME : OOK_FOUND_NONE;
}

/*
 * A pause is looked at when the mark after it comes, or when it gets too
 * long for any frame.
 */
enum ookFound ookCollector_add(struct ookCollector *c, const int16_t time,
                               const uint32_t tick, struct ookMessage *message)
{
    const bool silence = time <= -TIME_LIMIT;
    enum ookFound found = OOK_FOUND_NONE;

    if (silence)
        append(c, time);

    if (((time > 0) || silence) && !c->looked && (c->count > 0)
        && (c->times[c->count - 1U] <= -OOK_TRAIN_END_US)) {
        c->looked = true;
        found = look(c, tick, message);
    }

    if (!silence)
        append(c, time);
    if (time > 0)
        c->looked = false;

    return found;
}

const char *ookKind_name(const uint8_t kind)
{
    return (kind < OOK_KIND_NUM) ? kindNames[kind] : "?";
}

static void describeRemote(const struct ookMessage *m, char *text,
                           const size_t size)
{
    char trits[OOK_PT2262_MAX_TRITS + 1];

    switch (m->protocol) {
        case OOK_PROTOCOL_PT2262:
            ook_tritsToString(trits, sizeof(trits), m->id, m->argument);
            sniprintf(text, size, "PT2262 %s", trits);
            break;
        case OOK_PROTOCOL_EV1527:
            sniprintf(text, size, "EV1527 %05lX %u", (unsigned long)m->id,
                      m->argument);
            break;
        case OOK_PROTOCOL_INTERTECHNO:
            sniprintf(text, size, "Intertechno %07lX/%u %s",
                      (unsigned long)m->id, m->argument,
                      (m->extra != 0) ? "on" : "off");
            break;
        default:
            sniprintf(text, size, "%s %lX (%u bit)",
                      (m->protocol < OOK_PROTOCOL_COUNT) ?
                          remoteNames[m->protocol] :
                          "?",
                      (unsigned long)m->id, m->argument);
            break;
    }
}

void ookMessage_describe(const struct ookMessage *m, char *text,
                         const size_t size)
{
    char temperature[12] = "";
    char humidity[8] = "";
    char channel[6] = "";

    if (m->kind == OOK_KIND_REMOTE) {
        describeRemote(m, text, size);
        return;
    }
    if (m->kind == OOK_KIND_ROLLING) {
        sniprintf(text, size, "%s", ookKind_name(m->kind));
        return;
    }

    if (m->channel != 0)
        sniprintf(channel, sizeof(channel), "/%u", m->channel);
    if ((m->flags & OOK_HAS_TEMPERATURE) != 0)
        sniprintf(temperature, sizeof(temperature), " %s%d.%dC",
                  (m->temperature < 0) ? "-" : "", abs(m->temperature) / 10,
                  abs(m->temperature) % 10);
    if (m->humidity != OOK_NO_HUMIDITY)
        sniprintf(humidity, sizeof(humidity), " %u%%", m->humidity);

    sniprintf(text, size, "%s %lX%s%s%s%s", ookKind_name(m->kind),
              (unsigned long)m->id, channel, temperature, humidity,
              ((m->flags & OOK_BATTERY_LOW) != 0) ? " bat!" : "");
}
