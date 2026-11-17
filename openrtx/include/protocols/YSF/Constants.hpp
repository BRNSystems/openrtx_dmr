/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef YSF_CONSTANTS_H
#define YSF_CONSTANTS_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/*
 * Yaesu System Fusion (C4FM), as MMDVMHost and MMDVM_CM handle it
 * (https://github.com/g4klx/MMDVMHost, YSFDefines.h, YSFFICH.cpp,
 * YSFPayload.cpp; https://github.com/nostar/MMDVM_CM, YSF2DMR/ModeConv.cpp):
 * a 100 ms frame of 480 4FSK symbols at 4800 symbols per second, a sync
 * word, the frame information channel (FICH), then a payload of five 18-byte
 * blocks. In V/D mode 2 (DN) each block holds 40 bits of the data channel
 * and 104 bits of the voice channel, one AMBE+2 frame, the DMR vocoder.
 */

namespace YSF
{

static constexpr size_t FRAME_BYTES = 120;
static constexpr size_t SYNC_BYTES = 5;
static constexpr size_t FICH_BYTES = 25;
static constexpr size_t PAYLOAD_OFFSET = SYNC_BYTES + FICH_BYTES;
static constexpr size_t BLOCKS = 5;           ///< Payload blocks per frame.
static constexpr size_t BLOCK_BYTES = 18;     ///< Bytes of a payload block.
static constexpr size_t CALLSIGN_LENGTH = 10;
static constexpr size_t AMBE_FRAME_BYTES = 9; ///< DMR air order, 72 bits.

static constexpr size_t SYMBOL_RATE = 4800;
static constexpr size_t FRAME_SYMBOLS = FRAME_BYTES * 4;
static constexpr size_t SYNC_SYMBOLS = SYNC_BYTES * 4;

using frame_t = std::array<uint8_t, FRAME_BYTES>;
using ambe_t = std::array<uint8_t, AMBE_FRAME_BYTES>;
using callsign_t = std::array<uint8_t, CALLSIGN_LENGTH>;

/**
 * Sync word, at the start of every frame.
 */
static constexpr std::array<uint8_t, SYNC_BYTES> SYNC_WORD = {
    0xD4, 0x71, 0xC9, 0x63, 0x4D,
};

/**
 * Frame indicator of the FICH.
 */
enum class FrameType : uint8_t {
    HEADER = 0x00,
    COMMUNICATIONS = 0x01,
    TERMINATOR = 0x02,
    TEST = 0x03,
};

/**
 * Data type of the FICH.
 */
enum class DataType : uint8_t {
    VD_MODE1 = 0x00, ///< Voice and data, AMBE+2, DW.
    DATA_FR = 0x01,  ///< Data full rate.
    VD_MODE2 = 0x02, ///< Voice and data, AMBE+2, DN.
    VOICE_FR = 0x03, ///< Voice full rate, IMBE, VW.
};

} // namespace YSF

#endif // YSF_CONSTANTS_H
