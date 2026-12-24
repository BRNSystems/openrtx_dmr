/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef C6000_HALVES_H
#define C6000_HALVES_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>

/**
 * Which half of the HR_C6000 FM copy RAM the chip has just filled, without
 * any hardware access, and the stall timeout. The chip does not say which
 * half is new: the half whose last sample changed since the previous event
 * is taken as the new one; when neither or both changed, the halves
 * alternate. Design in docs/specs/hrc6000-fm-copy.md.
 */
class C6000Halves
{
public:
    /**
     * Constructor.
     */
    C6000Halves();

    /**
     * Destructor.
     */
    ~C6000Halves();

    /**
     * Start a new session.
     *
     * @param now: current time, in ms.
     * @param last0: last sample of half 0, read at the start.
     * @param last1: last sample of half 1, read at the start.
     */
    void reset(const uint32_t now, const uint16_t last0,
               const uint16_t last1);

    /**
     * Find the new half, at an FM copy event.
     *
     * @param now: current time, in ms.
     * @param last0: last sample of half 0, read now.
     * @param last1: last sample of half 1, read now.
     * @return the half just filled, 0 or 1.
     */
    uint8_t update(const uint32_t now, const uint16_t last0,
                   const uint16_t last1);

    /**
     * Set the stall timeout, STALL_MS until set. It is kept across
     * sessions.
     *
     * @param ms: timeout, in ms.
     */
    void setStallTime(const uint32_t ms);

    /**
     * Check the stall timeout: no event for the stall time. The timer
     * restarts, so a stall is reported once per stall time.
     *
     * @param now: current time, in ms.
     * @return true if the copy has stalled and must be restarted.
     */
    bool stalled(const uint32_t now);

    /// No event for this long restarts the copy (RF 10.6), ms.
    static constexpr uint32_t STALL_MS = 200;

private:
    uint32_t lastEvent; ///< Time of the last event or restart, ms.
    uint32_t stallMs;   ///< Stall timeout, ms.
    uint16_t prev0;     ///< Last sample of half 0 at the previous event.
    uint16_t prev1;     ///< Last sample of half 1 at the previous event.
    uint8_t lastHalf;   ///< Half found at the previous event.
};

#endif // C6000_HALVES_H
