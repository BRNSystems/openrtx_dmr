/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef P25_CONSTANTS_H
#define P25_CONSTANTS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * Project 25 phase 1, docs/specs/p25.md: numbers of the common air interface.
 */
namespace P25
{

static constexpr size_t SYNC_SYMBOLS = 24;  ///< Frame sync.
static constexpr size_t NID_SYMBOLS = 32;   ///< Network identifier.
static constexpr size_t STATUS_PERIOD = 36; ///< The last one is a status.
static constexpr size_t LDU_SYMBOLS = 840;  ///< Voice unit, no status.
static constexpr size_t CONTROL_BITS = 72;  ///< Link control word.

/**
 * Soft value of one level: symbols of +-3 are +-96.
 */
static constexpr int8_t SOFT_UNIT = 32;

using softUnit_t = std::array<int8_t, LDU_SYMBOLS>; ///< In SOFT_UNIT.

/**
 * Data unit ID.
 */
enum class UnitId : uint8_t {
    HEADER = 0x0,        ///< Start of a call.
    TERMINATOR = 0x3,    ///< End of a call.
    VOICE_1 = 0x5,       ///< Voice and the link control word.
    TRUNKING = 0x7,      ///< Trunking signalling.
    VOICE_2 = 0xA,       ///< Voice and the encryption sync word.
    PACKET = 0xC,        ///< Data.
    TERMINATOR_LC = 0xF, ///< End of a call, with link control.
};

} // namespace P25

#endif // P25_CONSTANTS_H
