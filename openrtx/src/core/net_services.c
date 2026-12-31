/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/net_services.h"
#include "core/fs.h"
#include "core/http_server.h"
#include "core/net_address.h"
#include "core/net_air.h"
#include "core/net_board.h"
#include "core/net_talk.h"
#include "core/netcard.h"
#include "core/settings.h"
#include "core/state.h"
#include "core/tcp.h"
#include "core/utils.h"
#include "peripherals/rng.h"
#include "protocols/data/sms_history.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHARGEN_WIDTH 72
#define CHARGEN_LINE (CHARGEN_WIDTH + 2)
#define CHARGEN_FIRST ' '
#define CHARGEN_CHARS 95 ///< Printable characters.

// SNTP, RFC 4330, 4
#define SNTP_BYTES 48
#define SNTP_LEAP_UNKNOWN 0xC0
#define SNTP_MODE_CLIENT 3
#define SNTP_MODE_SERVER 4
#define SNTP_STRATUM 10 ///< A clock set by hand, or by GPS some time ago.
#define SNTP_1900_TO_2020 3786825600U ///< Seconds to SMS_HISTORY_EPOCH_YEAR.

enum netPort {
    PORT_ECHO = 7,
    PORT_DISCARD = 9,
    PORT_DAYTIME = 13,
    PORT_QUOTE = 17,
    PORT_CHARGEN = 19,
    PORT_HTTP = 80,
    PORT_SNTP = 123,
};

#define BY_ITSELF 0xFF ///< Has a setting of its own: netTalk_isOn().

/**
 * A service of the radio.
 */
struct netService {
    /// Answer to a datagram, as netServices_udp(); NULL: not over UDP.
    int (*udp)(const uint8_t *data, const size_t len, uint8_t *out);
    uint16_t port;
    uint8_t level; ///< On from this enum netServices on, or BY_ITSELF.
    uint8_t tcp;   ///< enum tcpService.
    bool cableOnly; ///< Never by radio.
};

/**
 * The memory while there is a link and the services are on.
 */
struct netServer {
    struct tcpServer tcp;
    struct tcpConn conns[TCP_CONNS];
    struct httpServer http;
    struct netTalks talks;
    uint32_t line[TCP_CONNS]; ///< Lines of chargen sent.
};

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t rngMutex = PTHREAD_MUTEX_INITIALIZER;
static struct netServer *servers[2]; ///< Cable, radio. Under the mutex.

uint32_t netServices_random(void)
{
    // Powered for the moment only: it is seldom needed
    pthread_mutex_lock(&rngMutex);
    rng_init();
    const uint32_t value = rng_get();
    rng_terminate();
    pthread_mutex_unlock(&rngMutex);

    return value;
}

static uint32_t utcMinutes(const datetime_t *t)
{
    return sms_history_minutes(2000 + t->year, t->month, t->date, t->hour,
                              t->minute);
}

static int echoUdp(const uint8_t *data, const size_t len, uint8_t *out)
{
    if (len > NET_SERVICES_UDP_MAX)
        return 0;

    memcpy(out, data, len);
    return len;
}

static int discardUdp(const uint8_t *data, const size_t len, uint8_t *out)
{
    (void)data;
    (void)len;
    (void)out;
    return 0;
}

static int daytimeUdp(const uint8_t *data, const size_t len, uint8_t *out)
{
    const datetime_t t = state.time;

    (void)data;
    (void)len;
    return sniprintf((char *)out, NET_SERVICES_UDP_MAX,
                    "20%02u-%02d-%02d %02d:%02d:%02d UTC\r\n", t.year % 100U,
                    t.month, t.date, t.hour, t.minute, t.second);
}

static int sntpUdp(const uint8_t *data, const size_t len, uint8_t *out)
{
    const datetime_t t = state.time;
    const uint32_t minutes = utcMinutes(&t);

    if ((len < SNTP_BYTES) || ((data[0] & 0x07) != SNTP_MODE_CLIENT))
        return 0;

    memset(out, 0x00, SNTP_BYTES);
    out[0] = (data[0] & 0x38) | SNTP_MODE_SERVER; // Its version
    out[1] = SNTP_STRATUM;
    out[2] = data[2];
    memcpy(out + 12, "LOCL", 4);
    memcpy(out + 24, data + 40, 8); // When it asked
    if (minutes == 0) {
        out[0] |= SNTP_LEAP_UNKNOWN;
        return SNTP_BYTES;
    }

    const uint32_t seconds = SNTP_1900_TO_2020 + (minutes * 60U) + t.second;
    static const uint8_t stamps[] = { 16, 32, 40 }; // Set, received, sent
    for (size_t i = 0; i < ARRAY_SIZE(stamps); i++) {
        uint8_t *p = out + stamps[i];
        p[0] = seconds >> 24;
        p[1] = seconds >> 16;
        p[2] = seconds >> 8;
        p[3] = seconds;
    }
    return SNTP_BYTES;
}

static const struct netService services[] = {
    { .port = PORT_ECHO, .level = NET_SERVICES_TEST, .tcp = TCP_ECHO,
      .udp = echoUdp },
    { .port = PORT_DISCARD, .level = NET_SERVICES_TEST, .tcp = TCP_DISCARD,
      .udp = discardUdp },
    { .port = PORT_DAYTIME, .level = NET_SERVICES_TEST, .tcp = TCP_APP,
      .udp = daytimeUdp },
    { .port = PORT_CHARGEN, .level = NET_SERVICES_TEST, .tcp = TCP_APP,
      .cableOnly = true },
    { .port = PORT_HTTP, .level = NET_SERVICES_WEB, .tcp = TCP_APP },
    { .port = PORT_SNTP, .level = NET_SERVICES_TEST, .udp = sntpUdp },
    { .port = NET_TALK_SHELL, .level = BY_ITSELF, .tcp = TCP_DUPLEX },
    { .port = NET_TALK_ROOM, .level = BY_ITSELF, .tcp = TCP_DUPLEX },
};

static bool isOn(const struct netService *service)
{
    if (service->level == BY_ITSELF)
        return netTalk_isOn(service->port);

    return state.settings.netServices >= service->level;
}

bool netServices_isOn(void)
{
    return (state.settings.netServices != NET_SERVICES_OFF)
        || netTalk_isOn(NET_TALK_SHELL) || netTalk_isOn(NET_TALK_ROOM);
}

static const struct netService *findService(const uint8_t link, const uint16_t port)
{
    for (size_t i = 0; i < ARRAY_SIZE(services); i++) {
        if ((services[i].port == port)
            && ((link != NET_LINK_AIR) || !services[i].cableOnly)
            && isOn(&services[i]))
            return &services[i];
    }

    return NULL;
}

bool netServices_serves(const uint8_t link, const bool tcp, const uint16_t port)
{
    const struct netService *service = findService(link, port);

    return (service != NULL)
        && (tcp ? (service->tcp != TCP_REFUSE) : (service->udp != NULL));
}

/*
 * From tcp_input().
 */
static uint8_t cableService(const uint16_t port)
{
    const struct netService *service = findService(NET_LINK_USB, port);

    return (service != NULL) ? service->tcp : TCP_REFUSE;
}

static uint8_t airService(const uint16_t port)
{
    const struct netService *service = findService(NET_LINK_AIR, port);

    return (service != NULL) ? service->tcp : TCP_REFUSE;
}

int netServices_udp(const uint8_t link, const uint16_t srcPort,
                    const uint16_t port, const uint8_t *data, const size_t len,
                    uint8_t *out)
{
    const struct netService *service = findService(link, port);

    // Two services that answer each other would not end
    if ((srcPort == PORT_ECHO) || (srcPort == PORT_DAYTIME)
        || (srcPort == PORT_QUOTE) || (srcPort == PORT_CHARGEN))
        return 0;
    if ((service == NULL) || (service->udp == NULL))
        return -ECONNREFUSED;

    return service->udp(data, len, out);
}

static struct netServer **serverOf(const uint8_t link)
{
    return &servers[(link == NET_LINK_AIR) ? 1 : 0];
}

static uint32_t linkIp(const uint8_t link)
{
    return (link == NET_LINK_AIR) ? NETCARD_IP(netAir_id()) :
                                    netAddress_radio();
}

size_t netServices_tcp(const uint8_t link, const uint32_t srcIp,
                       const uint8_t *seg, const size_t len, const uint32_t now,
                       uint8_t *out)
{
    size_t answer;

    pthread_mutex_lock(&mutex);
    struct netServer *ns = *serverOf(link);
    if (ns != NULL)
        answer = tcp_input(&ns->tcp, srcIp, seg, len, now, out);
    else
        answer = tcp_refuse(linkIp(link), srcIp, seg, len, out);
    pthread_mutex_unlock(&mutex);

    return answer;
}

size_t netServices_poll(const uint8_t link, const uint32_t now, uint8_t *out,
                        uint32_t *dstIp)
{
    size_t len = 0;

    if (*serverOf(link) == NULL)
        return 0;

    pthread_mutex_lock(&mutex);
    struct netServer *ns = *serverOf(link);
    if (ns != NULL)
        len = tcp_poll(&ns->tcp, now, out, dstIp);
    pthread_mutex_unlock(&mutex);

    return len;
}

void netServices_pause(const uint8_t link, const uint32_t ms)
{
    struct netServer *ns = *serverOf(link);

    if (ns == NULL)
        return;

    pthread_mutex_lock(&mutex);
    tcp_pause(&ns->tcp, ms);
    pthread_mutex_unlock(&mutex);
}

void netServices_readHosts(void)
{
    struct fsFile *file;

    if (fs_open(&file, NET_ADDRESS_FILE, FS_O_READ) < 0)
        return;

    char *text = (char *)malloc(NET_ADDRESS_FILE_MAX);
    if (text != NULL) {
        const ssize_t len = fs_read(file, text, NET_ADDRESS_FILE_MAX);
        if (len > 0)
            netAddress_addHosts(text, len);
    }
    free(text);
    fs_close(file);
}

/*
 * The chat room is one for both networks.
 */
static void joinRooms(void)
{
    struct netServer *cable = servers[0];
    struct netServer *air = servers[1];

    netTalk_setNetworks((cable != NULL) ? &cable->talks : NULL,
                        (air != NULL) ? &air->talks : NULL);
}

static void release(const uint8_t link)
{
    struct netServer *old = *serverOf(link);

    pthread_mutex_lock(&mutex);
    *serverOf(link) = NULL;
    pthread_mutex_unlock(&mutex);

    for (size_t i = 0; i < TCP_CONNS; i++) {
        httpServer_drop(&old->http, i);
        netTalk_drop(&old->talks, i);
    }
    joinRooms();
    free(old);
    // What was written meanwhile, before the network is away for long
    if ((servers[0] == NULL) && (servers[1] == NULL)
        && (rtx_isTransmitting() == false))
        netBoard_flush();
}

static void start(const uint8_t link)
{
    struct netServer *fresh = (struct netServer *)calloc(1, sizeof(*fresh));
    const bool air = (link == NET_LINK_AIR);

    if (fresh == NULL)
        return;

    fresh->talks.air = air;
    tcp_init(&fresh->tcp, linkIp(link), netServices_random,
             air ? airService : cableService, air ? &tcp_air : &tcp_cable,
             fresh->conns, TCP_CONNS);
    httpServer_init(&fresh->http, netServices_random, linkIp(link), air);

    pthread_mutex_lock(&mutex);
    *serverOf(link) = fresh;
    pthread_mutex_unlock(&mutex);
    joinRooms();
}

/*
 * The next lines of chargen, RFC 864.
 */
static size_t chargen(uint32_t *line, uint8_t *out)
{
    size_t len = 0;

    while ((len + CHARGEN_LINE) <= TCP_BLOCK) {
        for (size_t i = 0; i < CHARGEN_WIDTH; i++)
            out[len + i] = CHARGEN_FIRST + ((*line + i) % CHARGEN_CHARS);
        out[len + CHARGEN_WIDTH] = '\r';
        out[len + CHARGEN_WIDTH + 1] = '\n';
        len += CHARGEN_LINE;
        (*line)++;
    }

    return len;
}

/*
 * A step of a connection of the small services, under the mutex: they only
 * write a few bytes.
 */
static bool runSmall(struct tcpConn *c, uint32_t *line)
{
    if (c->fresh && (c->state != TCP_SYN_RECEIVED)) {
        c->fresh = false;
        *line = 0;
        tcp_startSending(c);
    }
    if (tcp_canSend(c) == false)
        return false;

    if (c->port == PORT_CHARGEN) {
        if (c->peerDone)
            tcp_send(c, 0, true);
        else
            tcp_send(c, chargen(line, c->buf), false);
        return true;
    }

    tcp_send(c, daytimeUdp(NULL, 0, c->buf), true);
    return true;
}

/*
 * A step of the services on one link.
 */
static bool runLink(const uint8_t link, const bool isThere, const uint32_t now)
{
    const bool wanted = isThere && netServices_isOn();
    struct netServer *ns = *serverOf(link);
    bool more = false;

    if ((ns != NULL) && (!wanted || (ns->tcp.ip != linkIp(link))))
        release(link);
    if (wanted && (*serverOf(link) == NULL))
        start(link);
    ns = *serverOf(link);
    if (ns == NULL)
        return false;

    for (size_t i = 0; i < TCP_CONNS; i++) {
        struct tcpConn *c = &ns->tcp.conns[i];

        pthread_mutex_lock(&mutex);
        const bool isOpen = (c->state != TCP_FREE) && (c->service == TCP_APP);
        const bool isHttp = (c->port == PORT_HTTP);
        const bool isTalk = (c->state != TCP_FREE)
                         && (c->service == TCP_DUPLEX);
        if (isOpen && (isHttp == false))
            more |= runSmall(c, &ns->line[i]);
        pthread_mutex_unlock(&mutex);

        if (isOpen && isHttp)
            more |= httpServer_run(&ns->http, i, c, &mutex, now);
        else
            httpServer_drop(&ns->http, i);

        if (isTalk)
            more |= netTalk_run(&ns->talks, i, c, &mutex, now);
        else
            netTalk_drop(&ns->talks, i);
    }
    netTalk_runRoom(&ns->talks, now);

    return more;
}

bool netServices_run(const uint8_t links, const uint32_t now)
{
    const bool cable = runLink(NET_LINK_USB, (links & NET_LINK_USB) != 0, now);
    const bool air = runLink(NET_LINK_AIR, (links & NET_LINK_AIR) != 0, now);

    netBoard_run(now);

    return cable || air;
}
