/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef C6000_SLOTS_H
#define C6000_SLOTS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>
#include "interfaces/chip_modem.h"

/**
 * Slot sequence of a symbol transmission through the HR_C6000 physical
 * layer mode, without any hardware access: what to write into which TX RAM
 * half at each timeslot interrupt, when the PA may be on and when the
 * session ends. Design in docs/specs/hrc6000-symbol-tx.md.
 */
class C6000Slots
{
public:
    /**
     * What to write into the TX RAM half at an interrupt.
     */
    enum class Fill : uint8_t {
        NONE, ///< Nothing, the session is over.
        IDLE, ///< Idle symbols.
        DATA, ///< The next slot of symbols from the stream.
    };

    /**
     * Constructor.
     */
    C6000Slots();

    /**
     * Destructor.
     */
    ~C6000Slots();

    /**
     * Start a new session.
     *
     * @param now: current time, in ms.
     */
    void reset(const uint32_t now);

    /**
     * Advance to the next slot, at a timeslot interrupt.
     *
     * @param now: current time, in ms.
     * @param dataReady: a slot of symbols is waiting in the stream.
     * @return what to write into half(), now.
     */
    Fill interrupt(const uint32_t now, const bool dataReady);

    /**
     * Set the interrupt timeout, IRQ_TIMEOUT_MS until set. It is kept
     * across sessions.
     *
     * @param ms: timeout, in ms.
     */
    void setTimeout(const uint32_t ms);

    /**
     * Check the interrupt timeout: with no timeslot interrupt for the
     * timeout the session ends at once.
     *
     * @param now: current time, in ms.
     * @return true if the session ended now.
     */
    bool expire(const uint32_t now);

    /**
     * End the session after the data already given and one idle slot.
     */
    void stop();

    /**
     * End the session at the next interrupt, without an idle slot.
     */
    void abort();

    /**
     * @return the TX RAM half to write at this interrupt, 0 or 1.
     */
    uint8_t half() const
    {
        return writeHalf;
    }

    /**
     * @return true while the PA may be on.
     */
    bool paAllowed() const
    {
        return paOn;
    }

    /**
     * @return true once the session is over.
     */
    bool finished() const
    {
        return state == State::DONE;
    }

    /**
     * @return the number of slots sent idle because no data was ready.
     */
    uint32_t underruns() const
    {
        return underrunCount;
    }

    /**
     * Pack symbols into TX RAM bytes, four per byte, the first in bits 7:6
     * (RF 10.3). By default symbols +3, +1, -1, -3 map to the dibits 01,
     * 00, 10, 11 (ETSI TS 102 361-1, table 10.3, assumed for the chip,
     * docs/hardware-facts.md 4a), the other maps are there to test it. A
     * symbol 0 packs as the idle pattern, by default +1 on even and -1 on
     * odd positions.
     *
     * @param symbols: input symbols, a multiple of 4.
     * @param count: number of symbols.
     * @param out: count / 4 bytes.
     * @param map: dibits of the symbols, enum chipDibits.
     * @param idle: idle pattern, enum chipIdle.
     */
    static void pack(const int16_t *symbols, const size_t count,
                     uint8_t *out, const uint8_t map = CHIP_DIBITS_ETSI,
                     const uint8_t idle = CHIP_IDLE_ALTERNATE);

    /**
     * Fill a TX RAM half with idle symbols.
     *
     * @param out: bytes to fill.
     * @param len: number of bytes.
     * @param map: dibits of the symbols, enum chipDibits.
     * @param idle: idle pattern, enum chipIdle.
     */
    static void packIdle(uint8_t *out, const size_t len,
                         const uint8_t map = CHIP_DIBITS_ETSI,
                         const uint8_t idle = CHIP_IDLE_ALTERNATE);

    /**
     * Scale a calibrated modulation value (Mod1, register 0x46, or Mod2,
     * 0x45) to a deviation target: value * target / 1944 Hz, rounded
     * (modem-hrc6000.md 10.3, docs/hardware-facts.md section 4).
     *
     * @param cal: calibrated value.
     * @param targetHz: deviation target in Hz; for C4FM the deviation
     * divided by 0.946.
     * @param out: scaled value, clipped to 255.
     * @return 0 on success, -ERANGE if the value was clipped.
     */
    static int scaleModulation(const uint8_t cal, const uint32_t targetHz,
                               uint8_t *out);

    /// Slot length, symbols at 4800 symbols/s (RF 10.3).
    static constexpr size_t SLOT_SYMBOLS = 144;
    /// No timeslot interrupt for this long ends the session (spec).
    static constexpr uint32_t IRQ_TIMEOUT_MS = 200;
    /// Idle patterns the settings choose from.
    static constexpr size_t IDLE_PATTERNS = 4;
    /// Dibit maps the settings choose from.
    static constexpr size_t DIBIT_MAPS = 4;

private:
    enum class State : uint8_t {
        RUN,   ///< Sending idle symbols, then data.
        DRAIN, ///< No more data: idle slots, then the end.
        DONE,  ///< Session over.
    };

    /// Interrupt from which the PA may be on (RF 10.3).
    static constexpr uint32_t PA_IRQ = 2;
    /// First interrupt that writes data, on air in slot 3 (RF 10.3).
    static constexpr uint32_t DATA_IRQ = 2;
    /// Interrupts after the last data half: idle, idle, end.
    static constexpr uint32_t DRAIN_IRQS = 3;
    /// Calibrated values give this deviation (RF 10.3), Hz.
    static constexpr uint32_t CAL_DEVIATION_HZ = 1944;

    uint32_t irqCount;      ///< Interrupts in this session.
    uint32_t lastIrq;       ///< Time of the last interrupt, ms.
    uint32_t drainCount;    ///< Interrupts since the last data half.
    uint32_t underrunCount; ///< Slots sent idle for lack of data.
    uint32_t timeoutMs;     ///< Interrupt timeout, ms.
    State state;            ///< Session state.
    uint8_t writeHalf;      ///< TX RAM half for this interrupt.
    bool paOn;              ///< PA may be on.
    bool stopping;          ///< Stop requested, data still drained.
    bool aborting;          ///< End at the next interrupt.
};

#endif // C6000_SLOTS_H
