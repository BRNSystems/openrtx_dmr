/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_SPEED_CONTROL_H
#define M17_SPEED_CONTROL_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>
#include "core/m17_speed.h"

namespace M17
{

/**
 * Finds the fastest packet frames each other radio receives, from what its
 * answers to confirmed packets say was lost. Times are in ms.
 */
class SpeedControl
{
public:
    /**
     * Constructor.
     */
    SpeedControl();

    /**
     * Destructor.
     */
    ~SpeedControl();

    /**
     * Get the speed for a confirmed packet; now and then one to be tried.
     *
     * @param id: station number of the receiver.
     * @param now: current time.
     * @return the speed.
     */
    enum m17Speed pick(const uint32_t id, const long long now);

    /**
     * Get the speed for a packet without an answer: one that worked.
     *
     * @param id: station number of the receiver.
     * @param now: current time.
     * @return the speed, M17_SPEED_NORMAL if nothing is known.
     */
    enum m17Speed settled(const uint32_t id, const long long now) const;

    /**
     * Report how the first transmission of a confirmed packet went.
     *
     * @param id: station number of the receiver.
     * @param speed: speed used.
     * @param total: frames sent.
     * @param lost: frames lost, all of them without an answer.
     * @param now: current time.
     */
    void report(const uint32_t id, const enum m17Speed speed,
                const size_t total, const size_t lost, const long long now);

private:
    /**
     * What is known of a radio.
     */
    struct Peer {
        long long at;  ///< Last report.
        uint32_t id;   ///< Station number, 0 if unused.
        uint8_t speed; ///< enum m17Speed in use.
        uint8_t base;  ///< The one before, while a faster one is tried.
        uint8_t good;  ///< Packets in a row without a loss.
        uint8_t wait;  ///< ... needed before a faster one is tried.
        uint8_t step;  ///< How much faster that is.
        bool trying;   ///< speed is being tried.
    };

    /**
     * @return what is known of a radio, nullptr if nothing or it is too old.
     */
    const Peer *find(const uint32_t id, const long long now) const;

    static constexpr size_t PEERS = 4;           ///< Radios remembered.
    static constexpr long long KEEP_MS = 120000; ///< Then it is forgotten.
    static constexpr uint8_t FASTEST = M17_SPEED_NUM - 1;
    static constexpr uint8_t MIN_WAIT = 2;       ///< Least for wait.
    static constexpr uint8_t MAX_WAIT = 64;      ///< Most for wait.
    static constexpr uint8_t MAX_STEP = 2;       ///< Passes over one speed.
    static constexpr size_t BAD_SHARE = 4;       ///< Bad: more than 1/4 lost.

    std::array<Peer, PEERS> peers;
};

} // namespace M17

#endif // M17_SPEED_CONTROL_H
