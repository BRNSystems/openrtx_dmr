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
 * demodulator's baseband in. Options of the modem, set by the user to test
 * them on the radio, and counters and the deviation of each mode, for the
 * host link. Implemented by the target's radio driver.
 */

/**
 * Idle symbols the modem sends where there is no data.
 */
enum chipIdle {
    CHIP_IDLE_ALTERNATE = 0, ///< +1, -1, +1, ...: zero mean, least deviation.
    CHIP_IDLE_PLUS1,         ///< +1 only.
    CHIP_IDLE_MINUS1,        ///< -1 only.
    CHIP_IDLE_OUTER,         ///< +3, -3, +3, ...
};

/**
 * Bits of the symbols +3, +1, -1, -3 in the modem's TX RAM.
 */
enum chipDibits {
    CHIP_DIBITS_ETSI = 0, ///< 01 00 10 11, ETSI TS 102 361-1 table 10.3.
    CHIP_DIBITS_BINARY,   ///< 11 10 01 00.
    CHIP_DIBITS_GRAY,     ///< 10 11 01 00.
    CHIP_DIBITS_SWAPPED,  ///< 10 00 01 11, ETSI with the two bits swapped.
};

/**
 * Time without a modem interrupt after which the baseband is restarted and
 * a symbol transmission ended.
 */
enum chipTimeout {
    CHIP_TIMEOUT_200MS = 0, ///< The RF value (modem-hrc6000.md 10.3, 10.6).
    CHIP_TIMEOUT_100MS,
    CHIP_TIMEOUT_400MS,
    CHIP_TIMEOUT_800MS,
};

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
