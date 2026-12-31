/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_CONSTANTS_H
#define DSTAR_CONSTANTS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/*
 * Numbers of the D-STAR system, JARL STD7.0. Where each comes from is in
 * docs/specs/dstar.md.
 */
namespace DSTAR
{

static constexpr size_t SYNC_BITS = 24;     ///< Of either sync detector.
static constexpr size_t HEADER_BYTES = 41;  ///< Header with its check.
static constexpr size_t HEADER_BITS = 660;  ///< Header on the air.
static constexpr size_t VOICE_BYTES = 9;    ///< Voice frame of 20 ms.
static constexpr size_t DATA_BYTES = 3;     ///< Data frame of 20 ms.
static constexpr size_t FRAME_BITS = 96;    ///< Voice and data frame.
static constexpr size_t LAST_BITS = 48;     ///< End of a transmission.
static constexpr size_t SYNC_PERIOD = 21;   ///< Frames from sync to sync.
static constexpr size_t BIT_SYNC_BITS = 64; ///< 1010 before the header.
static constexpr size_t FRAME_SYNC_BITS = 15;
static constexpr size_t CALL_LENGTH = 8;    ///< Letters of a callsign.
static constexpr size_t SUFFIX_LENGTH = 4;  ///< Letters after the callsign.
static constexpr size_t TEXT_LENGTH = 20;   ///< Letters of a message.

/**
 * Level of a received bit without noise.
 */
static constexpr int8_t SOFT_UNIT = 32;

using header_t = std::array<uint8_t, HEADER_BYTES>;
using headerBits_t = std::array<uint8_t, (HEADER_BITS + 7) / 8>;
using softHeader_t = std::array<int8_t, HEADER_BITS>; ///< Ones positive.
using voice_t = std::array<uint8_t, VOICE_BYTES>;     ///< First bit in bit 0.
using data_t = std::array<uint8_t, DATA_BYTES>;       ///< First bit in bit 0.

/**
 * 15 bits after the bit sync, the first in bit 14.
 */
static constexpr uint32_t FRAME_SYNC = 0x7650;

/**
 * Data frame of the first and of every 21st frame, the first bit in bit 23.
 */
static constexpr uint32_t DATA_SYNC = 0xAAB468;

/**
 * End of a transmission, the first bit in bit 47.
 */
static constexpr uint64_t LAST_FRAME = 0xAAAAAAAA135EULL;

/**
 * Voice frame of silence.
 */
static constexpr voice_t SILENCE = {
    0x9E, 0x8D, 0x32, 0x88, 0x26, 0x1A, 0x3F, 0x61, 0xE8,
};

/**
 * Bits of the first flag byte.
 */
enum Flag : uint8_t {
    FLAG_DATA = 0x80,     ///< Data, not voice.
    FLAG_REPEATER = 0x40, ///< To go through a repeater.
    FLAG_BREAK = 0x20,    ///< Interrupts a communication.
    FLAG_CONTROL = 0x10,  ///< Control signal.
    FLAG_URGENT = 0x08,   ///< Urgent: receivers open their squelch.
};

} // namespace DSTAR

#endif // DSTAR_CONSTANTS_H
