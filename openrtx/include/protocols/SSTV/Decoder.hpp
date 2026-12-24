/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_DECODER_H
#define SSTV_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/SSTV/Modes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace SSTV
{

/**
 * SSTV picture decoder: tone frequencies in, from the Discriminator at 8 kHz;
 * VIS detection, sync re-timing of each frame, pixel averaging and colour
 * conversion; rows of the scaled picture out through a callback.
 *
 * The decoder works SEARCH_DELAY samples behind the newest one, so that the
 * sync of the next frame can be searched for before the current frame ends.
 */
class Decoder
{
public:
    /**
     * Receives one finished row of the picture.
     *
     * @param ctx: the pointer given to the constructor.
     * @param row: row index, 0 to height - 1, increasing.
     * @param rgb: width pixels, three bytes each (red, green, blue).
     * @param width: pixels in the row.
     */
    using RowCallback = void (*)(void *ctx, uint16_t row, const uint8_t *rgb,
                                 size_t width);

    /**
     * Constructor.
     *
     * @param width: output width, at most MAX_WIDTH.
     * @param height: output height, at most the lines of any mode (240).
     * @param callback: row receiver.
     * @param ctx: opaque pointer passed to callback.
     */
    Decoder(const uint16_t width, const uint16_t height,
            const RowCallback callback, void *ctx);

    /**
     * Destructor.
     */
    ~Decoder();

    /**
     * Drop any picture in progress and wait for a new VIS header.
     */
    void reset();

    /**
     * Process one frequency sample.
     *
     * @param frequency: tone frequency in Hz, at Discriminator::OUTPUT_RATE.
     * @return true if a row was passed to the callback.
     */
    bool sample(const int16_t frequency);

    /**
     * @return the mode of the picture being received, nullptr when none.
     */
    const Mode *mode() const
    {
        return current;
    }

    /**
     * @return the last VIS code received, supported or not.
     */
    uint8_t lastVis() const
    {
        return visCode;
    }

    /**
     * @return the number of VIS headers received since the last reset.
     */
    uint16_t visCount() const
    {
        return visHeaders;
    }

    static constexpr size_t MAX_WIDTH = 160; ///< Widest output row.

private:
    void hunt(const int16_t frequency);
    void startPicture(const Mode *mode, const uint32_t start);
    void endPicture();
    void decode(const int16_t frequency);
    bool searchSync();
    void flushPixel();
    void closeScan();
    void emitLines(const uint8_t count);
    void convertLine(const uint8_t line);

    static constexpr size_t RING_SIZE = 512;     ///< Power of two.
    static constexpr uint32_t SEARCH = 64;       ///< Sync search, ± samples.
    static constexpr uint32_t MAX_SYNC = 160;    ///< Longest sync (PD).
    static constexpr uint32_t SEARCH_DELAY = 2 * SEARCH + MAX_SYNC + 12;
    static constexpr uint8_t MAX_MISSES = 10;    ///< Missed syncs: signal lost.
    static constexpr int16_t SYNC_BELOW = 1350;  ///< Sync tone, Hz.
    static constexpr int16_t LEADER = 1900;      ///< VIS leader tone, Hz.
    static constexpr int16_t LEADER_WIDTH = 200; ///< Leader tolerance, Hz.
    static constexpr int16_t START_BELOW = 1500; ///< Start bit edge, Hz.
    static constexpr uint32_t SMOOTH = 16;       ///< VIS mean, 2 ms.
    static constexpr uint32_t LEADER_MIN = 800;  ///< 100 ms of leader.
    static constexpr uint32_t LEADER_DECAY = 40; ///< Per off-tone sample.
    static constexpr uint32_t VIS_SLOT = 240;    ///< 30 ms bit.
    static constexpr uint32_t VIS_FROM = 48;     ///< Bit average start.
    static constexpr uint32_t VIS_TO = 192;      ///< Bit average end.
    static constexpr uint8_t VIS_SLOTS = 10;     ///< Start, 8 bits, stop.
    static constexpr int32_t Q = 256;            ///< Positions: 1/Q sample.
    static constexpr size_t MAX_SCANS = 4;

    RowCallback callback;                ///< Row receiver.
    void *ctx;                           ///< Row receiver context.
    const Mode *current;                 ///< Picture in progress, or nullptr.
    std::array<int16_t, RING_SIZE> ring; ///< Frequency history.
    std::array<std::array<uint8_t, MAX_WIDTH>, NUM_CHANNELS> channels;
    std::array<uint8_t, 3 * MAX_WIDTH> rgb;    ///< Row being emitted.
    std::array<int32_t, MAX_SCANS> scanStart;  ///< In 1/Q sample.
    std::array<int32_t, MAX_SCANS> scanLength; ///< In 1/Q sample.
    uint32_t newest;                           ///< Samples received.
    uint32_t cursor;                           ///< Next sample to decode.
    uint32_t origin;      ///< End of the VIS of the current picture.
    uint32_t visStart;    ///< Start bit of the VIS being read.
    uint32_t leader;      ///< Leader samples seen.
    uint32_t leaderSaved; ///< Leader count when the VIS read started.
    uint32_t syncLength;  ///< Sync length of the current mode, samples.
    int32_t period;       ///< Frame period, 1/Q sample.
    int32_t frameStart;   ///< Start of the current frame, 1/Q sample.
    int32_t nextStart;    ///< Start of the next frame, 1/Q sample.
    int32_t visSum;       ///< Frequency sum of the current VIS slot.
    int32_t smoothSum;    ///< Sum of the last SMOOTH samples.
    int32_t accSum;       ///< Frequency sum of the current pixel.
    uint16_t width;       ///< Output width.
    uint16_t height;      ///< Output height.
    uint16_t accCount;    ///< Samples in accSum.
    uint16_t curX;        ///< Pixel being accumulated.
    uint16_t visBits;     ///< Data and parity bits read so far.
    uint16_t visHeaders;  ///< VIS headers received.
    int16_t frame;        ///< Current frame, -1 for Scottie's first.
    int16_t frames;       ///< Frames in the current picture.
    int16_t lastRow;      ///< Last row emitted.
    uint8_t visCode;      ///< Last VIS code.
    uint8_t misses;       ///< Syncs missed in a row.
    int8_t curScan;       ///< Scan being decoded, -1 for none.
    bool visActive;       ///< Reading a VIS header.
    bool searched;        ///< Sync of the next frame searched for.
    bool emitted;         ///< A row was emitted by the current sample.
};

} // namespace SSTV

#endif // SSTV_DECODER_H
