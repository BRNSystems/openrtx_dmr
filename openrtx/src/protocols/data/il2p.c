/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/il2p.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include "core/reed_solomon.h"
#include "protocols/data/ax25.h"

#define FIRST_ROOT 0U     ///< First root of the generator, as an exponent.
#define CONTROL_BYTES 13U ///< Header without its parity.
#define HEADER_PARITY 2U
#define BLOCK_PARITY 16U
#define BLOCK_DATA_MAX 239U
#define BLIND_CORRECTIONS 6 ///< Errors corrected in a block without the check.

#define LFSR_START 0x1FFU   ///< The nine bits before a block, all 1.
#define SIXBIT_OFFSET 0x20U
#define SIXBIT_MASK 0x3FU
#define BIT_UI 0x40U   ///< Byte 0.
#define BIT_TYPE 0x80U ///< Byte 1: translated header.
#define BIT_PARITY 0x80U ///< Byte 0: 16 bytes of parity in a block.
#define PID_FIRST 1U   ///< Bytes 1 to 4, bit 6, highest bit first.
#define PID_BITS 4U
#define PID_NO_LAYER3 0xFU
#define CONTROL_FIRST 5U ///< Bytes 5 to 11, bit 6.
#define CONTROL_BITS 7U
#define CONTROL_UI 0x28U ///< Opcode 101 of an unnumbered frame.
#define CONTROL_COMMAND 0x04U
#define CONTROL_POLL 0x40U
#define COUNT_FIRST 2U ///< Bytes 2 to 11, bit 7.
#define COUNT_BITS 10U

#define AX25_ADDRESSES 14U ///< Destination and source.
#define AX25_HEADER 16U    ///< With control and PID.
#define AX25_UI 0x03U
#define AX25_POLL 0x10U
#define AX25_NO_LAYER3 0xF0U
#define AX25_SSID 0x60U ///< Reserved bits of an SSID byte, set.
#define AX25_BIT7 0x80U
#define AX25_LAST 0x01U

/// Hamming (7,4) words of the check at the end.
static const uint8_t hamming[] = {
    0x00, 0x71, 0x62, 0x13, 0x54, 0x25, 0x36, 0x47,
    0x38, 0x49, 0x5A, 0x2B, 0x6C, 0x1D, 0x0E, 0x7F,
};

/*
 * x^9 + x^4 + 1: a bit sent depends on those sent 4 and 9 before. The state
 * holds the last nine sent, the newest lowest.
 */
static bool scramblerBit(const uint16_t state)
{
    return (((state >> 3) ^ (state >> 8)) & 1U) != 0U;
}

static void scramble(uint8_t *data, const size_t length)
{
    uint16_t state = LFSR_START;

    for (size_t i = 0U; i < length * 8U; i++) {
        const uint8_t mask = (uint8_t)(0x80U >> (i % 8U));
        if (scramblerBit(state))
            data[i / 8U] ^= mask;
        const bool sent = (data[i / 8U] & mask) != 0U;
        state = (uint16_t)((state << 1) | (sent ? 1U : 0U));
    }
}

static void descramble(uint8_t *data, const size_t length)
{
    uint16_t state = LFSR_START;

    for (size_t i = 0U; i < length * 8U; i++) {
        const uint8_t mask = (uint8_t)(0x80U >> (i % 8U));
        const bool sent = (data[i / 8U] & mask) != 0U;
        if (scramblerBit(state))
            data[i / 8U] ^= mask;
        state = (uint16_t)((state << 1) | (sent ? 1U : 0U));
    }
}

/*
 * A field of the header, one bit in each byte, highest bit first.
 */
static uint16_t getField(const uint8_t *header, const size_t first,
                         const size_t bits, const uint8_t mask)
{
    uint16_t value = 0U;

    for (size_t i = 0U; i < bits; i++)
        value = (uint16_t)((value << 1)
                           | (((header[first + i] & mask) != 0U) ? 1U : 0U));

    return value;
}

static void setField(uint8_t *header, const size_t first, const size_t bits,
                     const uint8_t mask, const uint16_t value)
{
    for (size_t i = 0U; i < bits; i++) {
        if (((value >> (bits - 1U - i)) & 1U) != 0U)
            header[first + i] |= mask;
    }
}

static size_t payloadCount(const uint8_t *control)
{
    return getField(control, COUNT_FIRST, COUNT_BITS, BIT_TYPE);
}

static size_t blockCount(const size_t payload)
{
    return (payload + BLOCK_DATA_MAX - 1U) / BLOCK_DATA_MAX;
}

/*
 * Data bytes of a block: the longer ones come first.
 */
static size_t blockData(const size_t payload, const size_t block)
{
    const size_t blocks = blockCount(payload);

    return (payload / blocks) + ((block < (payload % blocks)) ? 1U : 0U);
}

int il2p_decodeBlock(uint8_t *block, const size_t dataLength,
                     const size_t parityLength)
{
    const int corrected = rs_decode(block, dataLength + parityLength,
                                    parityLength, FIRST_ROOT, 0U);

    if (corrected >= 0)
        descramble(block, dataLength);

    return corrected;
}

/*
 * Whether the control fields say a UI frame without layer 3.
 */
static bool isUiFrame(const uint8_t *control)
{
    const uint16_t pid = getField(control, PID_FIRST, PID_BITS, BIT_UI);
    const uint16_t ui = getField(control, CONTROL_FIRST, CONTROL_BITS, BIT_UI);

    return ((control[0] & BIT_UI) != 0U) && (pid == PID_NO_LAYER3)
        && ((ui & (uint16_t)~(CONTROL_POLL | CONTROL_COMMAND)) == CONTROL_UI);
}

int il2p_packetLength(const uint8_t *header)
{
    uint8_t control[IL2P_HEADER_BYTES];

    memcpy(control, header, sizeof(control));
    if (il2p_decodeBlock(control, CONTROL_BYTES, HEADER_PARITY) < 0)
        return -EBADMSG;

    const size_t payload = payloadCount(control);
    const bool translated = (control[1] & BIT_TYPE) != 0U;
    const size_t before = translated ? AX25_HEADER : 0U;
    if (((before + payload) > IL2P_AX25_MAX)
        || (translated && !isUiFrame(control))
        || (!translated && (payload < AX25_HEADER)))
        return -EBADMSG;

    return (int)(IL2P_HEADER_BYTES + payload
                 + (blockCount(payload) * BLOCK_PARITY) + IL2P_CRC_BYTES);
}

/*
 * The AX.25 addresses, control field and PID of a translated header.
 */
static void expandHeader(const uint8_t *control, uint8_t *frame)
{
    const uint16_t ui = getField(control, CONTROL_FIRST, CONTROL_BITS, BIT_UI);
    const bool command = (ui & CONTROL_COMMAND) != 0U;
    const uint8_t ssid = control[CONTROL_BYTES - 1U];

    for (size_t i = 0U; i < AX25_CALLSIGN_LENGTH; i++) {
        const uint8_t to = control[i] & SIXBIT_MASK;
        const uint8_t from = control[AX25_CALLSIGN_LENGTH + i] & SIXBIT_MASK;
        frame[i] = (uint8_t)((to + SIXBIT_OFFSET) << 1);
        frame[AX25_CALLSIGN_LENGTH + 1U + i] = (uint8_t)((from + SIXBIT_OFFSET)
                                                         << 1);
    }
    frame[AX25_CALLSIGN_LENGTH] = (uint8_t)(AX25_SSID | ((ssid >> 4) << 1)
                                            | (command ? AX25_BIT7 : 0U));
    frame[AX25_ADDRESSES - 1U] = (uint8_t)(AX25_SSID | ((ssid & 0x0FU) << 1)
                                           | AX25_LAST
                                           | (command ? 0U : AX25_BIT7));
    frame[AX25_ADDRESSES] =
        (uint8_t)(AX25_UI | (((ui & CONTROL_POLL) != 0U) ? AX25_POLL : 0U));
    frame[AX25_ADDRESSES + 1U] = AX25_NO_LAYER3;
}

/*
 * The check at the end against the frame: each byte within a bit of the word
 * expected, all that the Hamming code corrects.
 */
static bool checkMatches(const uint8_t *check, const uint8_t *frame,
                         const size_t length)
{
    const uint16_t crc = ax25_fcs(frame, length);

    for (size_t i = 0U; i < IL2P_CRC_BYTES; i++) {
        const uint8_t nibble = (crc >> (12U - (4U * i))) & 0x0FU;
        const uint8_t wrong = (check[i] ^ hamming[nibble]) & 0x7FU;
        if (__builtin_popcount(wrong) > 1)
            return false;
    }

    return true;
}

int il2p_decode(uint8_t *packet, const size_t length, uint8_t *frame,
                const size_t capacity)
{
    if ((length < IL2P_HEADER_BYTES)
        || (il2p_packetLength(packet) != (int)length))
        return -EBADMSG;
    if (il2p_decodeBlock(packet, CONTROL_BYTES, HEADER_PARITY) < 0)
        return -EBADMSG;

    const size_t payload = payloadCount(packet);
    size_t used = 0U;
    if ((packet[1] & BIT_TYPE) != 0U)
        used = AX25_HEADER;
    if ((used + payload) > capacity)
        return -EBADMSG;
    if (used != 0U)
        expandHeader(packet, frame);

    // Without a payload only the check says that this was a packet
    bool certain = (payload != 0U);
    uint8_t *block = &packet[IL2P_HEADER_BYTES];
    for (size_t i = 0U; i < blockCount(payload); i++) {
        const size_t data = blockData(payload, i);
        const int corrected = il2p_decodeBlock(block, data, BLOCK_PARITY);
        if (corrected < 0)
            return -EBADMSG;
        if (corrected > BLIND_CORRECTIONS)
            certain = false;
        memcpy(&frame[used], block, data);
        used += data;
        block += data + BLOCK_PARITY;
    }

    if (!checkMatches(block, frame, used) && !certain)
        return -EBADMSG;

    return (int)used;
}

/*
 * Translate the header of an AX.25 UI frame. False for one that has to be
 * carried whole: with digipeaters, or characters not in the code.
 */
static bool compressHeader(const uint8_t *frame, uint8_t *control)
{
    if ((frame[AX25_ADDRESSES - 1U] & AX25_LAST) == 0U)
        return false;

    for (size_t i = 0U; i < AX25_CALLSIGN_LENGTH; i++) {
        const uint8_t to = frame[i] >> 1;
        const uint8_t from = frame[AX25_CALLSIGN_LENGTH + 1U + i] >> 1;
        if ((to < SIXBIT_OFFSET) || (to > (SIXBIT_OFFSET + SIXBIT_MASK))
            || (from < SIXBIT_OFFSET) || (from > (SIXBIT_OFFSET + SIXBIT_MASK)))
            return false;
        control[i] = (uint8_t)(to - SIXBIT_OFFSET);
        control[AX25_CALLSIGN_LENGTH + i] = (uint8_t)(from - SIXBIT_OFFSET);
    }

    const uint8_t to = frame[AX25_CALLSIGN_LENGTH];
    const uint8_t from = frame[AX25_ADDRESSES - 1U];
    control[CONTROL_BYTES - 1U] = (uint8_t)((((to >> 1) & 0x0FU) << 4)
                                            | ((from >> 1) & 0x0FU));

    uint16_t ui = CONTROL_UI;
    if ((to & AX25_BIT7) != 0U)
        ui |= CONTROL_COMMAND;
    if ((frame[AX25_ADDRESSES] & AX25_POLL) != 0U)
        ui |= CONTROL_POLL;

    control[0] |= BIT_UI;
    control[1] |= BIT_TYPE;
    setField(control, PID_FIRST, PID_BITS, BIT_UI, PID_NO_LAYER3);
    setField(control, CONTROL_FIRST, CONTROL_BITS, BIT_UI, ui);
    return true;
}

static void encodeBlock(uint8_t *block, const size_t dataLength,
                        const size_t parityLength)
{
    scramble(block, dataLength);
    rs_encode(block, dataLength, &block[dataLength], parityLength, FIRST_ROOT,
              0U);
}

int il2p_encode(const uint8_t *frame, const size_t length, uint8_t *packet,
                const size_t capacity)
{
    if ((length < AX25_HEADER) || (length > IL2P_AX25_MAX))
        return -EMSGSIZE;

    uint8_t control[CONTROL_BYTES] = { 0 };
    size_t carried = 0U; // Bytes of the frame the header stands for
    if (compressHeader(frame, control))
        carried = AX25_HEADER;
    else
        memset(control, 0, sizeof(control));

    const size_t payload = length - carried;
    // Reserved since v0.6, where it is always 16; before, 0 stood for less
    if (payload > 0U)
        control[0] |= BIT_PARITY;
    const size_t total = IL2P_SYNC_BYTES + IL2P_HEADER_BYTES + payload
                       + (blockCount(payload) * BLOCK_PARITY) + IL2P_CRC_BYTES;
    if (total > capacity)
        return -EMSGSIZE;

    packet[0] = (uint8_t)(IL2P_SYNC >> 16);
    packet[1] = (uint8_t)(IL2P_SYNC >> 8);
    packet[2] = (uint8_t)IL2P_SYNC;
    setField(control, COUNT_FIRST, COUNT_BITS, BIT_TYPE, (uint16_t)payload);
    memcpy(&packet[IL2P_SYNC_BYTES], control, sizeof(control));
    encodeBlock(&packet[IL2P_SYNC_BYTES], CONTROL_BYTES, HEADER_PARITY);

    uint8_t *block = &packet[IL2P_SYNC_BYTES + IL2P_HEADER_BYTES];
    for (size_t i = 0U; i < blockCount(payload); i++) {
        const size_t data = blockData(payload, i);
        memcpy(block, &frame[carried], data);
        encodeBlock(block, data, BLOCK_PARITY);
        carried += data;
        block += data + BLOCK_PARITY;
    }

    const uint16_t crc = ax25_fcs(frame, length);
    for (size_t i = 0U; i < IL2P_CRC_BYTES; i++)
        block[i] = hamming[(crc >> (12U - (4U * i))) & 0x0FU];

    return (int)total;
}

void il2p_toNrzi(uint8_t *data, const size_t length)
{
    bool before = true;

    for (size_t i = 0U; i < length; i++) {
        uint8_t bits = 0U;
        for (uint8_t bit = 0U; bit < 8U; bit++) {
            const bool tone = (data[i] & (0x80U >> bit)) != 0U;
            if (tone == before)
                bits |= (uint8_t)(1U << bit);
            before = tone;
        }
        data[i] = bits;
    }
}
