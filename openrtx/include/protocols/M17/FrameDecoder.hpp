/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FRAMEDECODER_H
#define FRAMEDECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>
#include <string>
#include <array>
#include "LinkSetupFrame.hpp"
#include "Viterbi.hpp"
#include "FrameBits.hpp"
#include "StreamFrame.hpp"
#include "PacketFrame.hpp"

namespace M17
{

enum class FrameType : uint8_t {
    PREAMBLE = 0,   ///< Frame contains a preamble.
    LINK_SETUP = 1, ///< Frame is a Link Setup Frame.
    STREAM = 2,     ///< Frame is a stream data frame.
    PACKET = 3,     ///< Frame is a packet data frame.
    EOT = 4,        ///< Frame is an End Of Transmission frame.
    UNKNOWN = 5,    ///< Frame is unknown.
    BERT = 6,       ///< Frame is a BERT frame, when enabled.
};

/**
 * M17 frame decoder.
 */
class FrameDecoder
{
public:
    /**
     * Constructor.
     */
    FrameDecoder();

    /**
     * Destructor.
     */
    ~FrameDecoder();

    /**
     * Clear the internal data structures.
     */
    void reset();

    /**
     * Decode an M17 frame, identifying its type. Frame data must contain the
     * sync word in the first two bytes.
     *
     * @param frame: byte array containing frame data.
     * @return the type of frame recognized.
     */
    FrameType decodeFrame(const frame_t &frame);

    /**
     * Decode a frame knowing how well each symbol was received, which gets
     * more out of a weak signal.
     *
     * @param frame: byte array containing frame data.
     * @param symbols: levels its symbols were received with.
     * @return the type of frame recognized.
     */
    FrameType decodeFrame(const frame_t &frame, const symbols_t &symbols);

    /**
     * Get the latest Link Setup Frame decoded. Check of the validity of the
     * data contained in the LSF is left to application code.
     *
     * @return a reference to the latest Link Setup Frame decoded.
     */
    const LinkSetupFrame &getLsf()
    {
        return lsf;
    }

    /**
     * Get the latest stream data frame decoded.
     *
     * @return a reference to the latest stream data frame decoded.
     */
    const StreamFrame &getStreamFrame()
    {
        return streamFrame;
    }

    /**
     * Check whether the payload of the last stream frame was accepted. A
     * rejected payload leaves getStreamFrame() returning the previous frame,
     * or a cleared one if none was accepted since the last reset().
     *
     * @return true if the last stream frame was decoded and accepted.
     */
    bool streamFrameValid() const
    {
        return streamValid;
    }

    /**
     * Get the latest packet data frame decoded.
     *
     * @return a reference to the latest packet data frame decoded.
     */
    const PacketFrame &getPacketFrame() const
    {
        return packetFrame;
    }

    /**
     * @return coded bits corrected in the latest packet frame, in thousandths
     * of all. A frame with too many is left empty.
     */
    uint32_t getPacketCorrected() const
    {
        return packetCorrected;
    }

    /**
     * Recognise BERT frames, which are not part of a normal transmission:
     * their sync word is two bits from the stream one.
     *
     * @param enable: true to decode BERT frames.
     */
    void enableBert(const bool enable)
    {
        bertEnabled = enable;
    }

    /**
     * Get the latest BERT frame decoded.
     *
     * @return a reference to its 197 bits.
     */
    const bert_t &getBertFrame() const
    {
        return bertFrame;
    }

    /**
     * @return bits the FEC corrected in the latest BERT frame.
     */
    uint16_t getBertCorrected() const
    {
        return bertCorrected;
    }

private:
    ///< Bits into the encoder in the longest frame, the LSF, tail included.
    static constexpr size_t MAX_STEPS = 244;

    /**
     * Decode a frame, see decodeFrame().
     *
     * @param symbols: levels of the symbols, nullptr if they are not known.
     */
    FrameType decode(const frame_t &frame, const symbols_t *symbols);

    /**
     * Determine frame type by searching which syncword among the standard M17
     * ones has the minumum hamming distance from the given one. If the hamming
     * distance exceeds a masimum absolute threshold the frame is declared of
     * unknown type.
     *
     * @param syncWord: frame syncword.
     * @return frame type based on the given syncword.
     */
    FrameType getFrameType(const std::array<uint8_t, 2> &syncWord);

    /**
     * Decode Link Setup Frame data and update the internal LSF field with
     * the new frame data.
     *
     * @param bits: bits of the frame.
     */
    void decodeLSF(const FrameBits &bits);

    /**
     * Decode stream data and update the internal LSF field with the new
     * frame data.
     *
     * @param lich: LICH block of the frame.
     * @param bits: bits of the frame after the LICH block.
     */
    void decodeStream(const lich_t &lich, const FrameBits &bits);

    /**
     * Decode packet data and update the internal packet frame field with the
     * new frame data.
     *
     * @param bits: bits of the frame.
     */
    void decodePacket(const FrameBits &bits);

    /**
     * Decode a BERT frame into the internal BERT frame field.
     *
     * @param bits: bits of the frame.
     * @param hardBits: the same, all taken as sure, to count the errors.
     */
    void decodeBert(const FrameBits &bits, const FrameBits &hardBits);

    /**
     * Decode a LICH block.
     *
     * @param segment: byte array where to store the decoded Link Setup Frame
     * segment. The last byte contains the segment number.
     * @param lich: LICH block to be decoded.
     * @return true when the LICH block is successfully decoded.
     */
    bool decodeLich(std::array<uint8_t, 6> &segment, const lich_t &lich);

    uint8_t lsfSegmentMap;      ///< Bitmap for LSF reassembly from LICH
    LinkSetupFrame lsf;         ///< Latest LSF received.
    LinkSetupFrame lsfFromLich; ///< LSF assembled from LICH segments.
    StreamFrame streamFrame;    ///< Latest stream dat frame received.
    bool streamValid;           ///< Last stream frame payload accepted.
    PacketFrame packetFrame;    ///< Latest packet data frame received.
    uint32_t packetCorrected;   ///< Bits corrected in it, in thousandths.
    bert_t bertFrame;           ///< Latest BERT frame received.
    uint16_t bertCorrected;     ///< Bits corrected in it.
    bool bertEnabled;           ///< BERT frames are recognised.
    BasicSoftViterbi<MAX_STEPS> viterbi; ///< Viterbi decoder.

    ///< Maximum allowed hamming distance when determining the frame type.
    static constexpr uint8_t MAX_SYNC_HAMM_DISTANCE = 4;

    ///< Most corrected bits allowed in a voice frame, 0xFFFF each if sure.
    static constexpr uint32_t MAX_CORRECTED = 10 * 0xFFFF;

    ///< The same for a packet frame: the CRC of the packet finds the rest.
    static constexpr uint32_t MAX_PACKET_CORRECTED = 15 * 0xFFFF;
};

} // namespace M17

#endif // FRAMEDECODER_H
