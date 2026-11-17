/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Frame layout and coding of MMDVMHost (https://github.com/g4klx/MMDVMHost,
 * YSFFICH.cpp, YSFPayload.cpp) and of the frames MMDVM_CM builds
 * (https://github.com/nostar/MMDVM_CM, YSF2DMR/YSF2DMR.cpp,
 * YSF2DMR/YSFPayload.cpp): the header and terminator carry CSD1 (destination
 * and source) and CSD2 (downlink and uplink), the communications frames
 * carry one field of the data channel each, by frame number.
 */

#include "protocols/YSF/FrameEncoder.hpp"
#include "protocols/YSF/Coding.hpp"
#include "protocols/M17/Golay.hpp"
#include "protocols/M17/Utils.hpp"
#include <cstring>

using namespace YSF;

static constexpr size_t FICH_WORDS = 4; ///< Golay(24,12) words.
static constexpr size_t DCH_BYTES = 10; ///< Data channel field.
static constexpr size_t DCH_BLOCK = 5;  ///< Its coded bytes per block.
static constexpr size_t CSD_BYTES = 20; ///< Header data field.
static constexpr size_t CSD_BLOCK = 9;  ///< Its coded bytes per block.
static constexpr size_t CRC_BYTES = 2;

/* Data channel field of each communications frame number */
enum dataChannelField {
    DCH_DESTINATION = 0,
    DCH_SOURCE = 1,
};

/*
 * Copy a callsign, space padded to 10 characters.
 */
static void setCallsign(callsign_t &dst, const char *src)
{
    dst.fill(' ');
    for (size_t i = 0; (i < dst.size()) && (src[i] != '\0'); i++)
        dst[i] = src[i];
}

/*
 * Append the CRC of the first len bytes, high byte first.
 */
static void addCrc(uint8_t *data, const size_t len)
{
    uint16_t crc = Coding::crc(data, len);

    data[len] = crc >> 8;
    data[len + 1] = crc & 0xFF;
}

FrameEncoder::FrameEncoder()
{
    reset("", "ALL", 0);
}

FrameEncoder::~FrameEncoder()
{
}

void FrameEncoder::reset(const char *source, const char *destination,
                         const uint8_t dgId)
{
    setCallsign(this->source, source);
    setCallsign(this->destination, destination);
    fich.reset();
    fich.setDgId(dgId);
    frameNumber = 0;
}

void FrameEncoder::encodeHeader(frame_t &frame)
{
    encodeStart(frame, FrameType::HEADER, 0);
    encodeHeaderData(frame);
}

void FrameEncoder::encodeVoice(frame_t &frame,
                               const std::array<ambe_t, BLOCKS> &voice)
{
    encodeStart(frame, FrameType::COMMUNICATIONS, frameNumber);

    // Destination, source, then spaces: no uplink or downlink, no remarks
    callsign_t data;
    data.fill(' ');
    if (frameNumber == DCH_DESTINATION)
        data = destination;
    if (frameNumber == DCH_SOURCE)
        data = source;
    encodeDataChannel(frame, data);

    for (size_t i = 0; i < BLOCKS; i++)
        Coding::encodeVoice(frame, i, voice[i]);

    frameNumber = (frameNumber + 1) % (fich.frameTotal() + 1);
}

void FrameEncoder::encodeTerminator(frame_t &frame)
{
    encodeStart(frame, FrameType::TERMINATOR, 0);
    encodeHeaderData(frame);
}

void FrameEncoder::encodeStart(frame_t &frame, const FrameType type,
                               const uint8_t number)
{
    frame.fill(0x00);
    std::copy(SYNC_WORD.begin(), SYNC_WORD.end(), frame.begin());

    fich.setFrameType(type);
    fich.setFrameNumber(number);
    encodeFich(frame);
}

void FrameEncoder::encodeFich(frame_t &frame)
{
    std::array<uint8_t, Fich::SIZE + CRC_BYTES> raw;
    std::copy(fich.data().begin(), fich.data().end(), raw.begin());
    addCrc(raw.data(), Fich::SIZE);

    // Four Golay(24,12) words of 12 bits each
    std::array<uint8_t, FICH_WORDS * 3> words;
    for (size_t i = 0; i < FICH_WORDS; i++) {
        size_t bit = i * 12;
        uint16_t value = 0;
        for (size_t j = 0; j < 12; j++)
            value = (value << 1) | (M17::getBit(raw, bit + j) ? 1 : 0);

        uint32_t word = M17::golay24_encode(value);
        words[(i * 3) + 0] = (word >> 16) & 0xFF;
        words[(i * 3) + 1] = (word >> 8) & 0xFF;
        words[(i * 3) + 2] = word & 0xFF;
    }

    std::array<uint8_t, FICH_BYTES> coded;
    encodeCoded(words, coded);
    std::copy(coded.begin(), coded.end(), frame.begin() + SYNC_BYTES);
}

void FrameEncoder::encodeHeaderData(frame_t &frame)
{
    std::array<uint8_t, CSD_BYTES + CRC_BYTES> csd;
    std::array<uint8_t, CSD_BLOCK * BLOCKS> coded;

    // CSD1: destination and source, in the first half of each block
    std::copy(destination.begin(), destination.end(), csd.begin());
    std::copy(source.begin(), source.end(), csd.begin() + CALLSIGN_LENGTH);
    Coding::whiten(csd.data(), CSD_BYTES);
    addCrc(csd.data(), CSD_BYTES);
    encodeCoded(csd, coded);
    for (size_t i = 0; i < BLOCKS; i++)
        memcpy(&frame[PAYLOAD_OFFSET + (i * BLOCK_BYTES)],
               &coded[i * CSD_BLOCK], CSD_BLOCK);

    // CSD2: no downlink or uplink, in the second half
    std::fill(csd.begin(), csd.begin() + CSD_BYTES, ' ');
    Coding::whiten(csd.data(), CSD_BYTES);
    addCrc(csd.data(), CSD_BYTES);
    encodeCoded(csd, coded);
    for (size_t i = 0; i < BLOCKS; i++)
        memcpy(&frame[PAYLOAD_OFFSET + (i * BLOCK_BYTES) + CSD_BLOCK],
               &coded[i * CSD_BLOCK], CSD_BLOCK);
}

void FrameEncoder::encodeDataChannel(frame_t &frame, const callsign_t &data)
{
    std::array<uint8_t, DCH_BYTES + CRC_BYTES> dch;
    std::array<uint8_t, DCH_BLOCK * BLOCKS> coded;

    std::copy(data.begin(), data.end(), dch.begin());
    Coding::whiten(dch.data(), DCH_BYTES);
    addCrc(dch.data(), DCH_BYTES);
    encodeCoded(dch, coded);

    for (size_t i = 0; i < BLOCKS; i++)
        memcpy(&frame[PAYLOAD_OFFSET + (i * BLOCK_BYTES)],
               &coded[i * DCH_BLOCK], DCH_BLOCK);
}

template <size_t IN, size_t OUT>
void FrameEncoder::encodeCoded(const std::array<uint8_t, IN> &in,
                               std::array<uint8_t, OUT> &out)
{
    static_assert(OUT == ((2 * IN) + 1), "Rate 1/2 and four tail bits");

    // The four zero tail bits are the first half of a flushed byte
    std::array<uint8_t, OUT + 1> convolved;
    encoder.reset();
    encoder.encode(in.data(), convolved.data(), IN);
    uint16_t tail = encoder.flush();
    memcpy(&convolved[2 * IN], &tail, sizeof(tail));

    const size_t dibits = (OUT * 8) / 2;
    const size_t columns = dibits / 20;
    for (size_t i = 0; i < dibits; i++) {
        size_t pos = Coding::dibitPosition(i, columns);
        M17::setBit(out, pos, M17::getBit(convolved, 2 * i));
        M17::setBit(out, pos + 1, M17::getBit(convolved, (2 * i) + 1));
    }
}
