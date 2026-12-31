/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/net_services.h"
#include "relay_radio.hpp"

#include "core/fs.h"

state_t state;
pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;
RelayRadio *RelayRadio::it = nullptr;

extern "C" {
bool rtx_isTransmitting()
{
    return RelayRadio::it->transmitting;
}

freq_t rtx_getTxFrequency()
{
    return RelayRadio::it->rxFrequency;
}

freq_t rtx_getRxFrequency()
{
    return RelayRadio::it->rxFrequency;
}

rtxStatus_t rtx_getCurrentStatus()
{
    return RelayRadio::it->status;
}

bool rtx_channelQuiet()
{
    return !RelayRadio::it->busy && !RelayRadio::it->transmitting;
}

void rtx_requestSmsTx(const uint8_t request)
{
    RelayRadio::it->status.smsTxRequest =
        (request == SMS_TX_REQUEST_CANCEL) ? SMS_TX_REQUEST_NONE : request;
}

void rtx_stopTx()
{
    RelayRadio::it->transmitting = false;
}

bool platform_getPttStatus()
{
    return RelayRadio::it->ptt;
}

int recorder_send(const char *path)
{
    RelayRadio::it->sent.push_back(path);
    RelayRadio::it->key(RelayRadio::it->sendMs);
    return 0;
}

int recorder_sendMorse(const char *text)
{
    RelayRadio::it->sent.push_back(std::string("ID:") + text);
    RelayRadio::it->key(4000);
    return 0;
}

bool recorder_sending()
{
    return RelayRadio::it->transmitting;
}

void recorder_stop()
{
    RelayRadio::it->transmitting = false;
}

void recorder_getStatus(struct recorderStatus *st)
{
    memset(st, 0, sizeof(*st));
    st->state = RelayRadio::it->transmitting ? RECORDER_SENDING : RECORDER_IDLE;
}

bool recorder_takeOver(struct recorderOver *over)
{
    auto &overs = RelayRadio::it->overs;
    if (overs.empty())
        return false;
    *over = overs.front();
    overs.erase(overs.begin());
    return true;
}

void recorder_watchOvers(const uint32_t)
{
}

void recorder_holdOver()
{
}

int fs_remove(const char *)
{
    return 0;
}

uint32_t netServices_random(void)
{
    static uint32_t value = 0;
    return value += 777;
}

bool rtx_isDmrMode(const uint8_t mode)
{
    return (mode == OPMODE_DMR) || (mode == OPMODE_DMR2);
}
}
