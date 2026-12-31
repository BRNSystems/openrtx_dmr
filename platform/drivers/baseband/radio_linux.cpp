/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "emulator/emulator.h"
#include "interfaces/radio.h"
#include <cstdio>
#include <string>

/*
 * The emulator's RSSI is the level of one carrier on the configured RX
 * frequency; tuned away from it, as the band scope does, the receiver hears
 * only the noise floor.
 */
static constexpr freq_t CARRIER_HALF_WIDTH = 6250; // Hz either side
static constexpr rssi_t NOISE_FLOOR        = -125; // dBm

static const rtxStatus_t *config;
static freq_t tunedFreq;

void radio_init(const rtxStatus_t *rtxState)
{
    config    = rtxState;
    tunedFreq = rtxState->rxFrequency;
    puts("radio_linux: init() called");
}

void radio_terminate()
{
    puts("radio_linux: terminate() called");
}

void radio_setOpmode(const enum opmode mode)
{
    std::string mStr(" ");
    if(mode == OPMODE_NONE) mStr = "NONE";
    if(mode == OPMODE_FM)   mStr = "FM";
    if(mode == OPMODE_DMR)  mStr = "DMR";
    if(mode == OPMODE_M17)  mStr = "M17";
    if(mode == OPMODE_SCOPE) mStr = "SCOPE";

    printf("radio_linux: setting opmode to %s\n", mStr.c_str());
}

bool radio_checkRxDigitalSquelch()
{
//     puts("radio_linux: radio_checkRxDigitalSquelch(), returning 'false'");
    return false;
}

void radio_enableRx()
{
    puts("radio_linux: enableRx() called");
}

void radio_enableTx()
{
    puts("radio_linux: enableTx() called");
}

void radio_disableRtx()
{
    puts("radio_linux: disableRtx() called");
}

void radio_setRxFrequency(const freq_t freq)
{
    tunedFreq = freq;
}

void radio_setTxLineIn(const bool line)
{
    printf("radio_linux: TX audio from the %s\n", line ? "MCU" : "microphone");
}

void radio_updateConfiguration()
{
    tunedFreq = config->rxFrequency;
    puts("radio_linux: updateConfiguration() called");
}

rssi_t radio_getRssi()
{
    const freq_t carrier = config->rxFrequency;
    const freq_t offset  = (tunedFreq > carrier) ? (tunedFreq - carrier)
                                                 : (carrier - tunedFreq);
    if(offset > CARRIER_HALF_WIDTH)
        return NOISE_FLOOR;

    return static_cast< rssi_t >(emulator_state.RSSI);
}

enum opstatus radio_getStatus()
{
    return OFF;
}
