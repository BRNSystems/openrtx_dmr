/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CHIP_MODEM_H
#define CHIP_MODEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * The radio's own modem, used by the digital modes instead of the MCU's
 * baseband on targets with CONFIG_CHIP_MODEM: symbols out, its FM
 * demodulator's baseband in. Counters and the deviation of each mode, for
 * the host link. Implemented by the target's radio driver.
 */

/**
 * Counters since boot and current state of the modem.
 */
struct chipModemStats {
    uint32_t txSessions;  ///< Symbol transmissions ended.
    uint32_t txSlots;     ///< Slots of symbols sent.
    uint32_t txUnderruns; ///< Slots sent idle for lack of symbols.
    uint32_t txTimeouts;  ///< Transmissions ended by a missing interrupt.
    uint32_t rxBlocks;    ///< Baseband blocks received.
    uint32_t rxRestarts;  ///< Baseband restarts after a stall.
    uint8_t txActive : 1, ///< A symbol transmission runs.
        paOn         : 1, ///< The modem lets the PA be on.
        rxActive     : 1, ///< The baseband is received.
        _reserved    : 5;
};

/**
 * Deviation of a mode through the modem.
 */
struct chipModemDeviation {
    uint16_t targetHz;  ///< Outer symbol deviation in use, Hz.
    uint16_t defaultHz; ///< Deviation of the mode by default, Hz.
    uint8_t mod1;       ///< Modulation value 1 at the current TX frequency.
    uint8_t mod2;       ///< Modulation value 2 at the current TX frequency.
    uint8_t clipped;    ///< 1 if a value was clipped at its maximum.
};

/**
 * Read the counters and the state of the modem.
 *
 * @param stats: filled with the counters.
 */
void chipModem_stats(struct chipModemStats *stats);

/**
 * Read the deviation of a mode and the modulation values it gives on the
 * current TX frequency.
 *
 * @param mode: operating mode, enum opmode.
 * @param dev: filled with the deviation.
 * @return 0 on success, -ENOTSUP for a mode not sent through the modem.
 */
int chipModem_getDeviation(const uint8_t mode, struct chipModemDeviation *dev);

/**
 * Set the deviation of a mode, until the next restart. It is applied at the
 * next radio configuration.
 *
 * @param mode: operating mode, enum opmode.
 * @param targetHz: outer symbol deviation, Hz; 0 for the default.
 * @return 0 on success, -ENOTSUP for a mode not sent through the modem,
 * -ERANGE for a deviation out of range.
 */
int chipModem_setDeviation(const uint8_t mode, const uint16_t targetHz);

#ifdef __cplusplus
}
#endif

#endif // CHIP_MODEM_H
