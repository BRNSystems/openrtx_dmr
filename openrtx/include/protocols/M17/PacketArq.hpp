/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_PACKET_ARQ_H
#define M17_PACKET_ARQ_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include "protocols/M17/Datatypes.hpp"

namespace M17
{

/**
 * What a transmission with confirmed frames is.
 */
enum class ArqKind : uint8_t {
    NONE = 0, ///< Not of this kind.
    DATA,     ///< Frames of a packet, an answer is wanted.
    ANSWER,   ///< The frames received so far.
};

/**
 * Block in the META field of the link setup frame of our own packet formats:
 * which frames of which packet follow, or were received.
 */
struct ArqInfo {
    uint64_t frames; ///< Bit N: frame N of the packet.
    uint32_t src;    ///< Station number of the sender of this block.
    uint32_t dst;    ///< Station number it is for.
    ArqKind kind;    ///< What it is.
    uint8_t seq;     ///< Number of the packet.
    uint8_t total;   ///< Frames of the packet.

    /**
     * Write the block.
     *
     * @param meta: META field to fill.
     */
    void store(meta_t &meta) const;

    /**
     * Read a block.
     *
     * @param meta: META field received.
     * @return true if it holds a valid one.
     */
    bool load(const meta_t &meta);
};

/**
 * Sender of confirmed packets, one at a time: sends the frames the other
 * radio does not have yet until it has all or the tries are used up. Times
 * are in ms.
 */
class ArqSender
{
public:
    /**
     * Constructor.
     */
    ArqSender();

    /**
     * Destructor.
     */
    ~ArqSender();

    /**
     * Start with a packet.
     *
     * @param src: own station number.
     * @param dst: station number of the receiver.
     * @param total: frames of the packet, 1 to MAX_FRAMES.
     * @param tries: transmissions at most, 1 to TRIES.
     * @param now: current time. It gives the first number after a restart, for
     * the receiver not to take the packet for one it has.
     */
    void start(const uint32_t src, const uint32_t dst, const size_t total,
               const uint8_t tries, const long long now);

    /**
     * @return true from start() until the packet has ended.
     */
    bool busy() const;

    /**
     * @return true when frames are to be sent now.
     */
    bool ready() const;

    /**
     * Begin a transmission.
     *
     * @return the block for its link setup frame.
     */
    const ArqInfo &begin();

    /**
     * Get the next frame of the transmission.
     *
     * @param index: filled with its number in the packet.
     * @return false after the last one.
     */
    bool next(size_t &index);

    /**
     * Report the end of the transmission.
     *
     * @param now: current time.
     */
    void sent(const long long now);

    /**
     * Take a received block into account; others' are ignored.
     *
     * @param info: received block.
     */
    void answer(const ArqInfo &info);

    /**
     * Check for a missing answer, and for the end of the packet.
     *
     * @param now: current time.
     * @param result: filled at the end with 0 if the other radio has the
     * packet, -ETIMEDOUT if it did not answer the last time, -EIO if it never
     * got it whole.
     * @return true once for each packet, when it ends.
     */
    bool poll(const long long now, int &result);

    /**
     * @return frames of the packet the first transmission lost, all of them if
     * it was not answered. Stays until the next start().
     */
    size_t firstLost() const;

    /**
     * Give up the packet, without a result.
     */
    void abort();

    static constexpr size_t MAX_FRAMES = 40;     ///< Most frames of a packet.
    static constexpr uint8_t TRIES = 4;          ///< Transmissions, at most.
    static constexpr long long ANSWER_MS = 1500; ///< Longest wait.

private:
    enum class State : uint8_t {
        IDLE,    ///< No packet.
        READY,   ///< Frames to send.
        SENDING, ///< On the air.
        WAITING, ///< For the answer.
        ENDED,   ///< The result was not taken yet.
    };

    /**
     * Send again, or end if no try is left.
     */
    void retry(const int error);

    long long deadline; ///< End of the wait for the answer.
    ArqInfo info;       ///< Block of the transmission.
    uint64_t missing;   ///< Frames the other radio does not have.
    int result;         ///< Of the packet that ended.
    uint8_t position;   ///< Next frame to look at in next().
    uint8_t triesLeft;  ///< Transmissions left.
    uint8_t lost;       ///< See firstLost().
    bool first;         ///< Nothing was answered or missed yet.
    uint8_t seq;        ///< Number of the last packet.
    bool numbered;      ///< seq is set.
    State state;        ///< State.
};

/**
 * Receiver of confirmed packets: keeps what frames of a packet are there from
 * one transmission to the next.
 */
class ArqReceiver
{
public:
    /**
     * Constructor.
     */
    ArqReceiver();

    /**
     * Destructor.
     */
    ~ArqReceiver();

    /**
     * Forget the packet.
     */
    void reset();

    /**
     * A transmission begins.
     *
     * @param info: its block.
     * @return true if it is a new packet: forget the frames of the one before.
     */
    bool begin(const ArqInfo &info);

    /**
     * Find out which frame was received.
     *
     * @param counter: number it carries, or for the last one of the packet
     * the bytes used.
     * @param last: it is the last one of the packet.
     * @param index: filled with its number.
     * @return false if it is not one to be expected: do not use it.
     */
    bool place(const uint8_t counter, const bool last, size_t &index) const;

    /**
     * A frame was received well.
     *
     * @param index: its number.
     * @param weight: how much had to be corrected in it.
     */
    void add(const size_t index, const uint8_t weight);

    /**
     * @return true if all frames are there and the packet was not taken yet.
     */
    bool full() const;

    /**
     * Report the CRC of a full packet.
     *
     * @param good: true if it was right. If not, the frames that needed the
     * most correction are asked again.
     */
    void checked(const bool good);

    /**
     * Take the answer once a transmission has ended.
     *
     * @param own: own station number.
     * @param info: filled with the answer.
     * @return false if none is to be given.
     */
    bool takeAnswer(const uint32_t own, ArqInfo &info);

private:
    ArqInfo info;    ///< Block of the last transmission.
    uint64_t frames; ///< Frames there.
    std::array<uint8_t, ArqSender::MAX_FRAMES> weights; ///< Of the frames.
    bool done;    ///< The packet was whole.
    bool pending; ///< An answer is to be given.
};

} // namespace M17

#endif // M17_PACKET_ARQ_H
