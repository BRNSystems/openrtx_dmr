/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_hostlink.h"
#include "core/hostlink.h"
#include "core/net_auth.h"
#include "core/net_services.h"
#include "core/slip.h"
#include "core/state.h"
#include "interfaces/delays.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define IN_BYTES 2048 ///< Bytes from the program that wait.
#define WRITE_TIMEOUT_MS 500

struct netHostlink {
    struct netAuthSession session;
    struct netHostlinkPeer peer;
    uint32_t now; ///< Tick of the last call of the link.
    uint16_t inRd;
    uint16_t inCount;
    uint16_t outLen; ///< Bytes in out, 0 when it is free.
    uint16_t outRd;  ///< Of them already sent.
    bool air;
    uint8_t in[IN_BYTES];
    uint8_t out[NET_HOSTLINK_FRAME_MAX];
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static struct netHostlink *nh; ///< Under the mutex.
static bool readOnly;          ///< Of the bytes read last; host link thread.

int netHostlink_start(const bool air)
{
    // The cable takes the place of the radio, never the other way
    if (netHostlink_active(true) && !air)
        netHostlink_stop();
    if (nh != NULL)
        return -EBUSY;

    struct netHostlink *fresh = (struct netHostlink *)calloc(1, sizeof(*fresh));
    if (fresh == NULL)
        return -ENOMEM;
    netAuth_init(&fresh->session, netServices_random);
    fresh->air = air;

    pthread_mutex_lock(&mutex);
    const bool taken = (nh != NULL);
    if (taken == false)
        nh = fresh;
    pthread_mutex_unlock(&mutex);
    if (taken)
        free(fresh);

    return taken ? -EBUSY : 0;
}

void netHostlink_stop(void)
{
    pthread_mutex_lock(&mutex);
    free(nh);
    nh = NULL;
    pthread_mutex_unlock(&mutex);
}

bool netHostlink_active(const bool air)
{
    pthread_mutex_lock(&mutex);
    const bool active = (nh != NULL) && (nh->air == air);
    pthread_mutex_unlock(&mutex);

    return active;
}

/*
 * Whether a program is logged in, under the mutex.
 */
static bool sessionOpen(void)
{
    const struct netPasswords passwords = netAuth_passwords(&state.settings);

    return netAuth_open(&nh->session, &passwords, nh->now);
}

/*
 * Queue bytes, under the mutex. Whole datagrams only: half a frame is of no
 * use.
 */
static void queueInput(const uint8_t *data, const size_t len)
{
    if ((nh->inCount + len) > IN_BYTES)
        return;

    for (size_t i = 0; i < len; i++)
        nh->in[(nh->inRd + nh->inCount + i) % IN_BYTES] = data[i];
    nh->inCount += len;
}

size_t netHostlink_input(const struct netHostlinkPeer *from,
                         const uint8_t *data, const size_t len,
                         const uint32_t now, uint8_t *out)
{
    const uint8_t *frames;
    size_t framesLen;
    size_t answer = 0;

    // A bare frame, as from a program that knows of no password
    if ((len > 0) && (data[0] == SLIP_END))
        return netHostlink_active(false) ? hostlink_refuse(data, len, out) : 0;

    pthread_mutex_lock(&mutex);
    if (nh != NULL) {
        const struct netPasswords passwords =
            netAuth_passwords(&state.settings);
        nh->now = now;
        answer = netAuth_input(&nh->session, &passwords, data, len, now, out,
                               &frames, &framesLen);
        // A login: what waits is of the one before, who may do more or less
        if ((frames != NULL) && (answer > 0)) {
            nh->inCount = 0;
            nh->outLen = 0;
            nh->outRd = 0;
        }
        if (frames != NULL) {
            nh->peer = *from;
            queueInput(frames, framesLen);
        }
    }
    pthread_mutex_unlock(&mutex);

    return answer;
}

size_t netHostlink_output(const uint32_t now, uint8_t *out,
                          struct netHostlinkPeer *to)
{
    size_t len = 0;

    pthread_mutex_lock(&mutex);
    if (nh != NULL)
        nh->now = now;
    if ((nh != NULL) && (nh->outLen > 0)) {
        len = nh->outLen - nh->outRd;
        if (nh->air && (len > NET_HOSTLINK_AIR_BYTES))
            len = NET_HOSTLINK_AIR_BYTES;
        if (sessionOpen()) {
            memcpy(out + NET_AUTH_DATA_OFFSET, nh->out + nh->outRd, len);
            nh->outRd += len;
            len = netAuth_seal(&nh->session, out, len);
            *to = nh->peer;
        } else {
            nh->outRd = nh->outLen;
            len = 0;
        }
        if (nh->outRd == nh->outLen) {
            nh->outRd = 0;
            nh->outLen = 0;
        }
    }
    pthread_mutex_unlock(&mutex);

    return len;
}

ssize_t netHostlink_read(void *buf, const size_t len)
{
    uint8_t *dst = (uint8_t *)buf;
    size_t n = 0;

    pthread_mutex_lock(&mutex);
    if (nh != NULL) {
        n = (nh->inCount < len) ? nh->inCount : len;
        for (size_t i = 0; i < n; i++)
            dst[i] = nh->in[(nh->inRd + i) % IN_BYTES];
        nh->inRd = (nh->inRd + n) % IN_BYTES;
        nh->inCount -= n;
        if (n > 0)
            readOnly = nh->session.readOnly;
    }
    pthread_mutex_unlock(&mutex);

    return n;
}

bool netHostlink_readOnly(void)
{
    return readOnly;
}

ssize_t netHostlink_write(const void *buf, const size_t len)
{
    if (len > NET_HOSTLINK_FRAME_MAX)
        return -1;

    for (int waited = 0; waited < WRITE_TIMEOUT_MS; waited++) {
        bool done = false;

        pthread_mutex_lock(&mutex);
        // By radio this thread sends too: it cannot wait for itself
        if ((nh == NULL) || (sessionOpen() == false)
            || (nh->air && (nh->outLen != 0))) {
            pthread_mutex_unlock(&mutex);
            return -1;
        }
        if (nh->outLen == 0) {
            memcpy(nh->out, buf, len);
            nh->outLen = len;
            done = true;
        }
        pthread_mutex_unlock(&mutex);

        if (done)
            return len;
        sleepFor(0, 1);
    }

    return -1;
}
