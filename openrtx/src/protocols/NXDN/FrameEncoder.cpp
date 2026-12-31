/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/NXDN/FrameEncoder.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/NXDN/Coding.hpp"
#include <algorithm>

using namespace NXDN;

/*
 * Frame sync word, table 4.4-2.
 */
static constexpr std::array<int8_t, FSW_SYMBOLS> FSW = {
    -3, 1, -3, 3, -3, -3, 3, 3, -1, 3,
};

static constexpr size_t SACCH_START = FSW_SYMBOLS + LICH_SYMBOLS;
static constexpr size_t HALF_START = SACCH_START + (SACCH_BITS / 2);
static constexpr size_t HALF_SYMBOLS = FACCH1_BITS / 2;
static constexpr size_t AMBE_SYMBOLS = 4 * AMBE_BYTES;

/*
 * Transmission modes of the voice call option, table 6.5.13: half rate voice.
 */
static constexpr uint8_t VOICE_MODE_4800 = 0;
static constexpr uint8_t VOICE_MODE_9600 = 2;

FrameEncoder::FrameEncoder()
    : call(), release(), ran(0), part(0), rate(Rate::BPS_4800)
{
}

FrameEncoder::~FrameEncoder()
{
}

void FrameEncoder::start(const Config &config)
{
    const CallType type = config.individual ? CallType::INDIVIDUAL :
                                              CallType::GROUP;

    ran = config.ran & 0x3F;
    rate = config.rate;
    part = 0;

    call.fill(0);
    call[0] = static_cast<uint8_t>(MessageType::VCALL);
    call[2] = (static_cast<uint8_t>(type) << 5)
            | ((rate == Rate::BPS_4800) ? VOICE_MODE_4800 : VOICE_MODE_9600);
    call[3] = config.source >> 8;
    call[4] = config.source & 0xFF;
    call[5] = config.destination >> 8;
    call[6] = config.destination & 0xFF;

    release = call;
    release[0] = static_cast<uint8_t>(MessageType::TX_REL);
    release[2] = static_cast<uint8_t>(type) << 5;
}

void FrameEncoder::encodeHeader(frame_t &frame)
{
    encodeSingle(frame, call);
}

bool FrameEncoder::wantsVoice() const
{
    return (rate == Rate::BPS_4800) || ((part % 2) == 0);
}

void FrameEncoder::encodeNext(frame_t &frame,
                              const std::array<ambe_t, 4> &voice)
{
    std::array<uint8_t, SACCH_BYTES> sacch = {};
    sacch[0] = ((3 - part) << 6) | ran;
    for (size_t i = 0; i < 18; i++)
        M17::setBit(sacch, 8 + i, M17::getBit(call, (18 * part) + i));

    const bool speech = wantsVoice();
    if (speech) {
        for (size_t i = 0; i < voice.size(); i++)
            Coding::encodeVoice(voice[i],
                                &frame[HALF_START + (i * AMBE_SYMBOLS)]);
    } else {
        Coding::encodeFacch(call, &frame[HALF_START]);
        Coding::encodeFacch(call, &frame[HALF_START + HALF_SYMBOLS]);
    }

    finish(frame, Usc::SACCH_SUPER, speech == false, sacch);
    part = (part + 1) % SUPERFRAME;
}

void FrameEncoder::encodeEnd(frame_t &frame)
{
    encodeSingle(frame, release);
}

void FrameEncoder::finish(frame_t &frame, const Usc usc, const bool facch,
                          const std::array<uint8_t, SACCH_BYTES> &sacch)
{
    std::copy(FSW.begin(), FSW.end(), frame.begin());

    // Direct channel, sent by a subscriber unit
    uint8_t lich = (static_cast<uint8_t>(RfType::RDCH) << 6)
                 | (static_cast<uint8_t>(usc) << 4) | (facch ? 0 : 0x0C);
    lich |= __builtin_popcount(lich >> 4) & 1;
    for (size_t i = 0; i < LICH_SYMBOLS; i++)
        frame[FSW_SYMBOLS + i] = (((lich << i) & 0x80) != 0) ? -3 : 3;

    Coding::encodeSacch(sacch, &frame[SACCH_START]);
    Coding::scramble(frame);
}

void FrameEncoder::encodeSingle(frame_t &frame, const facch_t &message) const
{
    std::array<uint8_t, SACCH_BYTES> sacch = {};
    sacch[0] = ran;
    sacch[1] = static_cast<uint8_t>(MessageType::IDLE);

    Coding::encodeFacch(message, &frame[HALF_START]);
    Coding::encodeFacch(message, &frame[HALF_START + HALF_SYMBOLS]);
    finish(frame, Usc::SACCH_SINGLE, true, sacch);
}
