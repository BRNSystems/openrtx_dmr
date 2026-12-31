/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_overview.h"
#include "core/dmr_net.h"
#include "core/net_address.h"
#include "core/net_air.h"
#include "core/net_services.h"
#include "core/net_talk.h"
#include "core/netbridge.h"
#include "core/netcard.h"
#include "core/remote_status.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>

#define PORT_ECHO 7 ///< Stands for all test services.
#define PORT_HTTP 80

enum row {
    HEAD_CABLE = 0,
    ROW_RADIO,
    ROW_PC,
    HEAD_AIR,
    ROW_AIR,
    ROW_SECOND,
    ROW_ANSWERS,
    ROW_PING,
    HEAD_OTHER,
    ROW_PRIVATE,
    ROW_ID,
    ROW_OWN,
    HEAD_SERVICES,
    ROW_PAGE,
    ROW_SHELL,
    ROW_CHAT,
    ROW_TESTS,
    ROW_HOSTLINK,
    ROW_STATUS,
    ROW_NUM,
};

/// Beside an address there is room for six letters on a small screen.
static const char *const names[ROW_NUM] = {
    [HEAD_CABLE] = "At the cable:",
    [ROW_RADIO] = "Radio",
    [ROW_PC] = "PC",
    [HEAD_AIR] = "On the air:",
    [ROW_AIR] = "Own ID",
    [ROW_SECOND] = "2nd ID",
    [ROW_ANSWERS] = "Answers",
    [ROW_PING] = "Ping",
    [HEAD_OTHER] = "PC by Addresses:",
    [ROW_PRIVATE] = "10.",
    [ROW_ID] = "12.ID",
    [ROW_OWN] = "Own",
    [HEAD_SERVICES] = "Services of the radio:",
    [ROW_PAGE] = "Web page 80",
    [ROW_SHELL] = "Command 23",
    [ROW_CHAT] = "Chat 87",
    [ROW_TESTS] = "Tests 7-123",
    [ROW_HOSTLINK] = "Host link 4007",
    [ROW_STATUS] = "Status 4008",
};

static void putIp(char *value, const uint32_t ip)
{
    sniprintf(value, NET_OVERVIEW_TEXT, "%u.%u.%u.%u", (unsigned int)(ip >> 24),
              (unsigned int)((ip >> 16) & 0xFF),
              (unsigned int)((ip >> 8) & 0xFF), (unsigned int)(ip & 0xFF));
}

static void putText(char *value, const char *text)
{
    sniprintf(value, NET_OVERVIEW_TEXT, "%s", text);
}

static bool hasSecond(void)
{
    return netAir_id() != state.settings.dmr_id;
}

static bool isShown(const uint8_t row)
{
    struct netAddresses at;

    switch (row) {
        case ROW_SECOND:
            return hasSecond();
        case ROW_OWN:
            return netAddress_calculate(NET_ADDRESS_OWN, state.settings.netIp,
                                        state.settings.dmr_id, &at)
                == NET_ADDRESS_OWN;
        default:
            return true;
    }
}

static void putPc(char *value, const uint8_t mode)
{
    struct netAddresses at;

    netAddress_calculate(mode, state.settings.netIp, state.settings.dmr_id,
                         &at);
    putIp(value, at.pc);
}

/*
 * An address by radio.
 */
static void putAir(char *value, const uint32_t id)
{
    if (id == 0)
        putText(value, "No DMR ID");
    else
        putIp(value, NETCARD_IP(id));
}

/*
 * Whether the PC can send answers: it gets every packet left for it.
 */
static bool pcAnswers(void)
{
    return netbridge_active() && rtx_carriesIp(state.channel.mode)
        && (state.settings.usbNetTx != NETBRIDGE_TX_OFF)
        && (dmrNet_check() == 0);
}

/*
 * Whether the radio does.
 */
static bool radioAnswers(void)
{
    return netAir_isUp() && (dmrNet_check() == 0);
}

static void putAnswers(char *value)
{
    const bool pc = pcAnswers();
    const bool radio = radioAnswers() && !hasSecond();

    if (pc && radio)
        putText(value, "Both");
    else
        putText(value, pc ? "PC" : (radio ? "Radio" : "Nobody"));
}

static void putPing(char *value)
{
    const bool on = (state.settings.dmrPingReply != 0) && (dmrNet_check() == 0);
    const bool pc = pcAnswers();
    const bool radio = on && ((netbridge_active() == false) || hasSecond());

    if (pc && radio)
        putText(value, "Both");
    else
        putText(value, pc ? "PC" : (radio ? "Radio" : "Nobody"));
}

/*
 * Where a service of the radio answers now.
 */
static void putWhere(char *value, const bool cable, const bool air)
{
    static const char *const where[] = { "Off", "Cable", "Air", "Both" };
    const bool onCable = cable && netbridge_active();
    const bool onAir = air && radioAnswers();

    if ((cable || air) && !onCable && !onAir)
        putText(value, "Waits");
    else
        putText(value, where[(onCable ? 1 : 0) + (onAir ? 2 : 0)]);
}

static void putService(char *value, const uint16_t port)
{
    const bool air = (state.settings.netAir != 0);

    putWhere(value, netServices_serves(NET_LINK_USB, true, port),
             air && netServices_serves(NET_LINK_AIR, true, port));
}

static void putHostlink(char *value)
{
    const bool hasPassword = (state.settings.netPassword[0] != '\0');
    const bool air = (state.settings.netAir != 0)
                  && (state.settings.netAirHostlink != 0)
                  && (state.settings.netServices != NET_SERVICES_OFF);

    putWhere(value, hasPassword,
             hasPassword && air && (netbridge_active() == false));
}

int netOverview_row(const uint8_t index, char *name, char *value)
{
    struct netAddresses at;
    uint8_t left = index;
    uint8_t row = 0;

    while ((row < ROW_NUM) && ((left > 0) || !isShown(row))) {
        if (isShown(row))
            left--;
        row++;
    }
    if (row >= ROW_NUM)
        return -ENOENT;

    putText(name, names[row]);
    netAddress_calculate(state.settings.netAddress, state.settings.netIp,
                         state.settings.dmr_id, &at);
    switch (row) {
        case ROW_RADIO:
            putIp(value, at.radio);
            break;
        case ROW_PC:
            putIp(value, at.pc);
            break;
        case ROW_AIR:
            putAir(value, state.settings.dmr_id);
            break;
        case ROW_SECOND:
            putAir(value, netAir_id());
            break;
        case ROW_ANSWERS:
            putAnswers(value);
            break;
        case ROW_PRIVATE:
            putPc(value, NET_ADDRESS_PRIVATE);
            break;
        case ROW_ID:
            putPc(value, NET_ADDRESS_ID);
            break;
        case ROW_OWN:
            putPc(value, NET_ADDRESS_OWN);
            break;
        case ROW_PAGE:
            putService(value, PORT_HTTP);
            break;
        case ROW_SHELL:
            putService(value, NET_TALK_SHELL);
            break;
        case ROW_CHAT:
            putService(value, NET_TALK_ROOM);
            break;
        case ROW_TESTS:
            putService(value, PORT_ECHO);
            break;
        case ROW_HOSTLINK:
            putHostlink(value);
            break;
        case ROW_STATUS:
            putWhere(value, false,
                     state.settings.remoteStatus != REMOTE_STATUS_OFF);
            break;
        case ROW_PING:
            putPing(value);
            break;
        default:
            value[0] = '\0';
            break;
    }

    return 0;
}
