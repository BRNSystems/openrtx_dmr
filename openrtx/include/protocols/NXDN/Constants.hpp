/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NXDN_CONSTANTS_H
#define NXDN_CONSTANTS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/*
 * Numbers of the NXDN Common Air Interface, NXDN TS 1-A version 1.3. The
 * section and table of each is in docs/specs/nxdn.md.
 */
namespace NXDN
{

static constexpr size_t FSW_SYMBOLS = 10;    ///< Frame sync word.
static constexpr size_t LICH_SYMBOLS = 8;    ///< Link information channel.
static constexpr size_t FRAME_SYMBOLS = 192; ///< Whole frame.
static constexpr size_t SACCH_BITS = 60;     ///< Slow channel, on the air.
static constexpr size_t FACCH1_BITS = 144;   ///< Fast channel, on the air.
static constexpr size_t PREAMBLE_SYMBOLS = 12; ///< Before the first frame.
static constexpr size_t SACCH_BYTES = 4;     ///< SR 8, message 18, CRC 6.
static constexpr size_t FACCH1_BYTES = 10;   ///< Message, without the CRC.
static constexpr size_t AMBE_BYTES = 9;      ///< Voice frame of 20 ms.
static constexpr size_t HALF_VOICES = 2;     ///< Voice frames per half.
static constexpr size_t SUPERFRAME = 4;      ///< Frames of a superframe.
static constexpr uint16_t MAX_ID = 0xFFEF;   ///< Highest unit or group ID.
static constexpr uint16_t ALL_ID = 0xFFFF;   ///< Everyone.

/**
 * Level of the symbol 1 in a received frame.
 */
static constexpr int8_t SOFT_UNIT = 32;

using ambe_t = std::array<uint8_t, AMBE_BYTES>;        ///< As a DMR one.
using softFrame_t = std::array<int8_t, FRAME_SYMBOLS>; ///< In SOFT_UNIT.
using frame_t = std::array<int8_t, FRAME_SYMBOLS>;     ///< -3 to +3.
using facch_t = std::array<uint8_t, FACCH1_BYTES>;     ///< Layer 3 message.

/**
 * Symbol rates, the values of the setting nxdn_rate.
 */
enum class Rate : uint8_t {
    BPS_4800 = 0, ///< 2400 symbols/s in 6.25 kHz.
    BPS_9600 = 1, ///< 4800 symbols/s in 12.5 kHz.
};

/**
 * RF channel types of the LICH.
 */
enum class RfType : uint8_t {
    RCCH = 0,   ///< Control channel of a trunked system.
    RTCH = 1,   ///< Traffic channel of a trunked system.
    RDCH = 2,   ///< Direct and conventional repeater channel.
    RTCH_C = 3, ///< Composite control and traffic channel.
};

/**
 * Functional channels of the LICH, on all channels but RCCH.
 */
enum class Usc : uint8_t {
    SACCH_SINGLE = 0, ///< SACCH complete in itself.
    UDCH = 1,         ///< Data or FACCH2.
    SACCH_SUPER = 2,  ///< A quarter of a SACCH.
    SACCH_IDLE = 3,   ///< A quarter of a SACCH, nothing sent.
};

/**
 * Message types.
 */
enum class MessageType : uint8_t {
    VCALL = 0x01,  ///< Voice call.
    TX_REL = 0x08, ///< End of the call.
    IDLE = 0x10,   ///< Nothing.
};

/**
 * Call types of a voice call.
 */
enum class CallType : uint8_t {
    BROADCAST = 0,
    GROUP = 1,
    UNSPECIFIED = 2,
    INDIVIDUAL = 4,
    INTERCONNECT = 6,
    SPEED_DIAL = 7,
};

/**
 * Ciphers of a voice call.
 */
enum class Cipher : uint8_t {
    NONE = 0,
    SCRAMBLE = 1,
    DES = 2,
    AES = 3,
};

} // namespace NXDN

#endif // NXDN_CONSTANTS_H
