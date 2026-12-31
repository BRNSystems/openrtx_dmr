/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/Golay.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/CodePuncturing.hpp"
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/Utils.hpp"
#include <algorithm>

using namespace M17;

/**
 * Bits into the convolutional encoder in each frame, with the tail.
 */
enum codedSteps {
    LSF_STEPS = 244,
    STREAM_STEPS = 148,
    PACKET_STEPS = 210,
    BERT_STEPS = 201,
    PACKET_BITS = 368, ///< Coded bits of a packet frame.
};

static constexpr uint32_t SURE = 0xFFFF; // A sure bit corrected

FrameDecoder::FrameDecoder()
    : streamValid(false)
    , packetCorrected(0)
    , bertCorrected(0)
    , bertEnabled(false)
{
    bertFrame.fill(0);
}

FrameDecoder::~FrameDecoder()
{
}

void FrameDecoder::reset()
{
    lsfSegmentMap = 0;
    lsf.clear();
    lsfFromLich.clear();
    streamFrame.clear();
    streamValid = false;
    packetFrame.clear();
}

FrameType FrameDecoder::decodeFrame(const frame_t &frame)
{
    return decode(frame, nullptr);
}

FrameType FrameDecoder::decodeFrame(const frame_t &frame,
                                    const symbols_t &symbols)
{
    return decode(frame, &symbols);
}

FrameType FrameDecoder::decode(const frame_t &frame, const symbols_t *symbols)
{
    static constexpr size_t LICH_BITS = std::tuple_size<lich_t>::value * 8;

    const std::array<uint8_t, 2> syncWord = { frame[0], frame[1] };
    const FrameBits hardBits(frame, nullptr);
    const FrameBits bits(frame, symbols);

    auto type = getFrameType(syncWord);

    switch (type) {
        case FrameType::LINK_SETUP:
            decodeLSF(bits);
            break;

        case FrameType::STREAM: {
            lich_t lich;
            for (size_t i = 0; i < LICH_BITS; i++)
                setBit(lich, i, hardBits[i] != 0);

            decodeStream(lich, FrameBits(frame, symbols, LICH_BITS));
        } break;

        case FrameType::PACKET:
            decodePacket(bits);
            break;

        case FrameType::BERT:
            decodeBert(bits, hardBits);
            break;

        case FrameType::EOT:
            break; // EOT conveys termination only; no payload to decode.

        default:
            break;
    }

    return type;
}

FrameType FrameDecoder::getFrameType(const std::array<uint8_t, 2> &syncWord)
{
    // Preamble
    FrameType type = FrameType::PREAMBLE;
    uint8_t minDistance = hammingDistance(syncWord[0], 0x77)
                        + hammingDistance(syncWord[1], 0x77);

    // Link setup frame
    uint8_t hammDistance = hammingDistance(syncWord[0], LSF_SYNC_WORD[0])
                         + hammingDistance(syncWord[1], LSF_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::LINK_SETUP;
        minDistance = hammDistance;
    }

    // Stream frame
    hammDistance = hammingDistance(syncWord[0], STREAM_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], STREAM_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::STREAM;
        minDistance = hammDistance;
    }

    // Packet frame
    hammDistance = hammingDistance(syncWord[0], PACKET_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], PACKET_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::PACKET;
        minDistance = hammDistance;
    }

    // EOT frame
    hammDistance = hammingDistance(syncWord[0], EOT_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], EOT_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::EOT;
        minDistance = hammDistance;
    }

    // BERT frame, only while enabled
    if (bertEnabled) {
        hammDistance = hammingDistance(syncWord[0], BERT_SYNC_WORD[0])
                     + hammingDistance(syncWord[1], BERT_SYNC_WORD[1]);

        if (hammDistance < minDistance) {
            type = FrameType::BERT;
            minDistance = hammDistance;
        }
    }

    // Check value of minimum hamming distance found, if exceeds the allowed
    // limit consider the frame as of unknown type.
    if (minDistance > MAX_SYNC_HAMM_DISTANCE) {
        type = FrameType::UNKNOWN;
    }

    return type;
}

void FrameDecoder::decodeLSF(const FrameBits &bits)
{
    std::array<uint8_t, sizeof(LinkSetupFrame)> tmp;

    viterbi.decodeRun(bits, LSF_STEPS, tmp.data(), tmp.size(), LSF_PUNCTURE);
    memcpy(&lsf.data, tmp.data(), tmp.size());

    // An LSF starts a new transmission: LICH segments collected so far
    // belong to the previous one
    lsfSegmentMap = 0;
}

void FrameDecoder::decodePacket(const FrameBits &bits)
{
    packetFrame.clear();

    // Extract and decode packet data
    std::array<uint8_t, PacketFrame::FRAME_SIZE> tmp;

    uint32_t corrected = viterbi.decodeRun(bits, PACKET_STEPS, tmp.data(),
                                           tmp.size(), PACKET_PUNCTURE);
    packetCorrected = ((corrected / 0xFF) * 1000) / (PACKET_BITS * 0x101);

    // Viterbi decoding of P3-punctured packets produces a 2-bit right shift:
    // encoding 26 bytes (208 bits) with flush gives 210 Viterbi steps → 420
    // coded bits, punctured by P3 to 368 bits (46 bytes). The 210-step decode
    // outputs 208 bits, leaving a 2-bit offset. Realign left 2 bits; the last
    // byte's low 2 bits become zero (spec reserved bits).
    for (size_t i = 0; i < tmp.size(); ++i) {
        uint8_t currentByte = tmp[i];
        uint8_t nextByte = (i < tmp.size() - 1) ? tmp[i + 1] : 0;

        tmp[i] = (currentByte << 2) | (nextByte >> 6);
    }

    if (corrected < MAX_PACKET_CORRECTED)
        memcpy(&packetFrame.frameData, tmp.data(), tmp.size());
}

void FrameDecoder::decodeBert(const FrameBits &bits, const FrameBits &hardBits)
{
    // 201 Viterbi steps, the 197 bits and the flush. Each decision is about
    // the bit four steps back, so the 200 bits out start three bits before
    // the pattern: realign left, as for packets
    uint32_t corrected = viterbi.decodeRun(hardBits, BERT_STEPS,
                                           bertFrame.data(), bertFrame.size(),
                                           DATA_PUNCTURE);
    bertCorrected = (corrected + (SURE / 2)) / SURE;

    viterbi.decodeRun(bits, BERT_STEPS, bertFrame.data(), bertFrame.size(),
                      DATA_PUNCTURE);

    for (size_t i = 0; i < bertFrame.size(); i++) {
        uint8_t next = (i < bertFrame.size() - 1) ? bertFrame[i + 1] : 0;
        bertFrame[i] = (bertFrame[i] << 3) | (next >> 5);
    }
}

void FrameDecoder::decodeStream(const lich_t &lich, const FrameBits &bits)
{
    // Extract and unpack the LICH segment contained at beginning of frame
    std::array<uint8_t, 6> lsfSegment;
    bool decodeOk = decodeLich(lsfSegment, lich);

    if (decodeOk) {
        // Append LICH segment
        uint8_t segmentNum = lsfSegment[5];
        uint8_t segmentSize = lsfSegment.size() - 1;
        uint8_t *ptr = reinterpret_cast<uint8_t *>(&lsfFromLich.data);
        ptr += segmentNum * segmentSize;
        memcpy(ptr, lsfSegment.data(), segmentSize);

        // Mark this segment as present
        lsfSegmentMap |= 1 << segmentNum;

        // META may change at a superframe boundary: six segments taken from two
        // superframes then fail the CRC. Keep them in that case, newer ones
        // overwrite them until all six are from the same superframe.
        if ((lsfSegmentMap == 0x3F) && lsfFromLich.valid()) {
            lsf = lsfFromLich;
            lsfSegmentMap = 0;
            lsfFromLich.clear();
        }
    }

    // Extract and decode stream data
    std::array<uint8_t, sizeof(StreamFrame)> tmp;

    // Skip payload copy if BER is too high to avoid audio artifacts
    uint32_t corrected = viterbi.decodeRun(bits, STREAM_STEPS, tmp.data(),
                                           tmp.size(), DATA_PUNCTURE);
    streamValid = (corrected < MAX_CORRECTED);
    if (streamValid)
        memcpy(&streamFrame.frameData, tmp.data(), tmp.size());
}

bool FrameDecoder::decodeLich(std::array<uint8_t, 6> &segment,
                              const lich_t &lich)
{
    /*
     * Extract and unpack the LICH segment contained in the frame header.
     * The LICH segment is composed of four blocks of Golay(24,12) encoded data
     * and carries five bytes of the original Link Setup Frame. The sixth byte
     * is the segment number, allowing to determine the correct position of the
     * segment when reassembling the LSF.
     *
     * NOTE: LICH data is stored in big-endian format, swap and shift after
     * memcpy convert it to little-endian.
     */

    segment.fill(0x00);

    size_t index = 0;
    uint32_t block = 0;

    for (size_t i = 0; i < 4; i++) {
        memcpy(&block, lich.data() + 3 * i, 3);
        block = __builtin_bswap32(block) >> 8;
        uint16_t decoded = golay24_decode(block);

        // Unrecoverable error, abort decoding
        if (decoded == 0xFFFF) {
            segment.fill(0x00);
            return false;
        }

        if (i & 1) {
            segment[index++] |= (decoded >> 8);     // upper 4 bits
            segment[index++] = (decoded & 0xFF);    // lower 8 bits
        } else {
            segment[index++] |= (decoded >> 4);     // upper 8 bits
            segment[index] = (decoded & 0x0F) << 4; // lower 4 bits
        }
    }

    // Last byte of the segment contains the segment number, shift left
    // by five when packing the LICH. The segment number must range between
    // zero and five.
    segment[5] >>= 5;

    if (segment[5] > 5)
        return false;

    return true;
}
