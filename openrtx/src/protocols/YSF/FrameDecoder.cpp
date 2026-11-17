/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The decoding of MMDVMHost (https://github.com/g4klx/MMDVMHost, YSFFICH.cpp,
 * YSFPayload.cpp processHeaderData() and processVDMode2Data()).
 */

#include "protocols/YSF/FrameDecoder.hpp"
#include "protocols/YSF/Coding.hpp"
#include "protocols/M17/Golay.hpp"
#include "protocols/M17/Utils.hpp"
#include <cstring>

using namespace YSF;

static constexpr size_t FICH_WORDS = 4;
static constexpr size_t DCH_BYTES = 10;
static constexpr size_t DCH_BLOCK = 5;
static constexpr size_t CSD_BYTES = 20;
static constexpr size_t CSD_BLOCK = 9;
static constexpr size_t CRC_BYTES = 2;

/*
 * Check the CRC that follows the first len bytes.
 */
static bool crcOk(const uint8_t *data, const size_t len)
{
    uint16_t crc = Coding::crc(data, len);

    return (data[len] == (crc >> 8)) && (data[len + 1] == (crc & 0xFF));
}

FrameDecoder::FrameDecoder()
{
    reset();
}

FrameDecoder::~FrameDecoder()
{
}

void FrameDecoder::reset()
{
    src.fill(' ');
    dst.fill(' ');
    lastFich.reset();
}

bool FrameDecoder::decode(const frame_t &frame)
{
    if (decodeFich(frame) == false)
        return false;

    switch (lastFich.frameType()) {
        case FrameType::HEADER:
        case FrameType::TERMINATOR:
            decodeHeaderData(frame);
            break;
        case FrameType::COMMUNICATIONS:
            if (lastFich.dataType() == DataType::VD_MODE2)
                decodeDataChannel(frame);
            break;
        default:
            break;
    }

    return true;
}

uint8_t FrameDecoder::decodeVoice(const frame_t &frame, const size_t block,
                                  ambe_t &ambe) const
{
    return Coding::decodeVoice(frame, block, ambe);
}

bool FrameDecoder::decodeFich(const frame_t &frame)
{
    std::array<uint8_t, FICH_BYTES> coded;
    std::array<uint8_t, FICH_WORDS * 3> words;
    std::copy(frame.begin() + SYNC_BYTES,
              frame.begin() + SYNC_BYTES + FICH_BYTES, coded.begin());
    decodeCoded(coded, words);

    std::array<uint8_t, Fich::SIZE + CRC_BYTES> raw = {};
    for (size_t i = 0; i < FICH_WORDS; i++) {
        uint32_t word = (words[i * 3] << 16) | (words[(i * 3) + 1] << 8)
                      | words[(i * 3) + 2];
        uint16_t value = M17::golay24_decode(word);
        if (value == 0xFFFF)
            return false;

        for (size_t j = 0; j < 12; j++)
            M17::setBit(raw, (i * 12) + j, (value >> (11 - j)) & 1);
    }

    if (crcOk(raw.data(), Fich::SIZE) == false)
        return false;

    std::array<uint8_t, Fich::SIZE> info;
    std::copy(raw.begin(), raw.begin() + Fich::SIZE, info.begin());
    lastFich.setData(info);
    return true;
}

void FrameDecoder::decodeHeaderData(const frame_t &frame)
{
    std::array<uint8_t, CSD_BLOCK * BLOCKS> coded;
    std::array<uint8_t, CSD_BYTES + CRC_BYTES> csd;

    // CSD1, in the first half of each block: destination and source
    for (size_t i = 0; i < BLOCKS; i++)
        memcpy(&coded[i * CSD_BLOCK],
               &frame[PAYLOAD_OFFSET + (i * BLOCK_BYTES)], CSD_BLOCK);
    decodeCoded(coded, csd);

    if (crcOk(csd.data(), CSD_BYTES) == false)
        return;

    Coding::whiten(csd.data(), CSD_BYTES);
    std::copy(csd.begin(), csd.begin() + CALLSIGN_LENGTH, dst.begin());
    std::copy(csd.begin() + CALLSIGN_LENGTH, csd.begin() + CSD_BYTES,
              src.begin());
}

void FrameDecoder::decodeDataChannel(const frame_t &frame)
{
    std::array<uint8_t, DCH_BLOCK * BLOCKS> coded;
    std::array<uint8_t, DCH_BYTES + CRC_BYTES> dch;
    uint8_t number = lastFich.frameNumber();

    // Only the destination and source are kept
    if (number > 1)
        return;

    for (size_t i = 0; i < BLOCKS; i++)
        memcpy(&coded[i * DCH_BLOCK],
               &frame[PAYLOAD_OFFSET + (i * BLOCK_BYTES)], DCH_BLOCK);
    decodeCoded(coded, dch);

    if (crcOk(dch.data(), DCH_BYTES) == false)
        return;

    Coding::whiten(dch.data(), DCH_BYTES);
    callsign_t &field = (number == 0) ? dst : src;
    std::copy(dch.begin(), dch.begin() + DCH_BYTES, field.begin());
}

template <size_t IN, size_t OUT>
void FrameDecoder::decodeCoded(const std::array<uint8_t, IN> &in,
                               std::array<uint8_t, OUT> &out)
{
    static_assert(IN == ((2 * OUT) + 1), "Rate 1/2 and four tail bits");

    const size_t dibits = (IN * 8) / 2;
    const size_t columns = dibits / 20;
    std::array<uint8_t, IN> convolved;
    for (size_t i = 0; i < dibits; i++) {
        size_t pos = Coding::dibitPosition(i, columns);
        M17::setBit(convolved, 2 * i, M17::getBit(in, pos));
        M17::setBit(convolved, (2 * i) + 1, M17::getBit(in, pos + 1));
    }

    viterbi.decode(convolved, out);
}
