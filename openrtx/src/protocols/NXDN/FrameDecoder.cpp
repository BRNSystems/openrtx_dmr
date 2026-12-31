/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/NXDN/FrameDecoder.hpp"
#include "protocols/M17/Utils.hpp"

using namespace NXDN;

/*
 * Places of the fields in a frame, in symbols.
 */
static constexpr size_t SACCH_START = FSW_SYMBOLS + LICH_SYMBOLS;
static constexpr size_t HALF_START = SACCH_START + (SACCH_BITS / 2);
static constexpr size_t HALF_SYMBOLS = FACCH1_BITS / 2;
static constexpr size_t AMBE_SYMBOLS = 4 * AMBE_BYTES;

static constexpr uint8_t VOICE_MODE_FULL_RATE = 3; // Table 6.5.13

static_assert(HALF_START + (2 * HALF_SYMBOLS) == FRAME_SYMBOLS,
              "The fields do not fill the frame");

FrameDecoder::FrameDecoder()
{
    reset();
}

FrameDecoder::~FrameDecoder()
{
}

void FrameDecoder::reset()
{
    current = {};
    message.fill(0);
    voiceNum = 0;
    parts = 0;
    lastRan = RAN_UNKNOWN;
    inCall = false;
}

FrameDecoder::Event FrameDecoder::decode(softFrame_t &frame, const uint8_t ran)
{
    voiceNum = 0;
    Coding::scramble(frame);

    const int lich = readLich(&frame[FSW_SYMBOLS]);
    if (lich < 0)
        return Event::NONE;

    std::array<uint8_t, SACCH_BYTES> sacch;
    const bool sacchOk = coding.decodeSacch(&frame[SACCH_START], sacch);
    if (sacchOk)
        lastRan = sacch[0] & 0x3F;
    if ((ran != 0) && (lastRan != ran)) {
        parts = 0;
        return Event::NONE;
    }

    const Usc usc = static_cast<Usc>((lich >> 3) & 3);
    const uint8_t steal = (lich >> 1) & 3;
    Event event = Event::NONE;

    if ((usc != Usc::SACCH_SUPER) || (sacchOk == false))
        parts = 0;
    else if (collect(sacch))
        event = takeMessage(message.data());

    // A bit of steal is clear for a half that holds a FACCH1
    std::array<const int8_t *, 4> found;
    size_t foundNum = 0;
    for (size_t half = 0; half < 2; half++) {
        const int8_t *symbols = &frame[HALF_START + (half * HALF_SYMBOLS)];
        if ((steal & (2 >> half)) != 0) {
            for (size_t i = 0; i < HALF_VOICES; i++)
                found[foundNum++] = &symbols[i * AMBE_SYMBOLS];
            continue;
        }

        facch_t facch;
        if (coding.decodeFacch(symbols, facch) == false)
            continue;
        const Event now = takeMessage(facch.data());
        if (now != Event::NONE)
            event = now;
    }

    if (event == Event::END)
        return event;
    if (inCall == false)
        return Event::NONE;

    if ((usc == Usc::SACCH_SUPER) && (current.cipher == Cipher::NONE)
        && (current.fullRate == false)) {
        voiceAt = found;
        voiceNum = foundNum;
    }

    return Event::CALL;
}

const Call &FrameDecoder::call() const
{
    return current;
}

uint8_t FrameDecoder::ran() const
{
    return (lastRan == RAN_UNKNOWN) ? 0 : lastRan;
}

size_t FrameDecoder::voices() const
{
    return voiceNum;
}

void FrameDecoder::voice(const size_t index, ambe_t &ambe) const
{
    Coding::decodeVoice(voiceAt[index], ambe);
}

int FrameDecoder::readLich(const int8_t *symbols)
{
    uint8_t bits = 0;
    for (size_t i = 0; i < LICH_SYMBOLS; i++)
        bits = (bits << 1) | ((symbols[i] < 0) ? 1 : 0);

    // Even parity over the four highest bits
    if ((__builtin_popcount(bits >> 4) & 1) != (bits & 1))
        return -1;

    const uint8_t lich = bits >> 1;
    const RfType type = static_cast<RfType>(lich >> 5);
    const Usc usc = static_cast<Usc>((lich >> 3) & 3);
    if ((type == RfType::RCCH) || (usc == Usc::UDCH))
        return -1;

    return lich;
}

bool FrameDecoder::collect(const std::array<uint8_t, SACCH_BYTES> &part)
{
    const uint8_t index = 3 - (part[0] >> 6);
    if (index != parts) {
        parts = 0;
        if (index != 0)
            return false;
    }

    for (size_t i = 0; i < 18; i++)
        M17::setBit(message, (18 * index) + i, M17::getBit(part, 8 + i));
    parts = (index + 1) % SUPERFRAME;

    return parts == 0;
}

FrameDecoder::Event FrameDecoder::takeMessage(const uint8_t *data)
{
    switch (static_cast<MessageType>(data[0] & 0x3F)) {
        case MessageType::VCALL:
            current.emergency = (data[1] & 0x80) != 0;
            current.type = static_cast<CallType>(data[2] >> 5);
            current.fullRate = (data[2] & 7) == VOICE_MODE_FULL_RATE;
            current.source = (data[3] << 8) | data[4];
            current.destination = (data[5] << 8) | data[6];
            current.cipher = static_cast<Cipher>(data[7] >> 6);
            inCall = true;
            return Event::CALL;
        case MessageType::TX_REL:
            inCall = false;
            return Event::END;
        default:
            return Event::NONE;
    }
}
