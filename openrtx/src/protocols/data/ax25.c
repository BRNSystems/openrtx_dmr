/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/ax25.h"

#include <string.h>

#define AX25_CONTROL_UI 0x03U
#define AX25_PID_NO_LAYER3 0xF0U
#define AX25_FLAG 0x7EU
#define AX25_MAX_INFORMATION 256U
#define AX25_SSID_REPEATED 0x80U ///< H bit of a digipeater address.

static bool valid_address(const struct ax25_address *address)
{
    if ((address == NULL) || (address->ssid > 15U))
        return false;

    bool hasCharacter = false;
    for (size_t i = 0; i < AX25_CALLSIGN_LENGTH; i++) {
        const char character = address->callsign[i];
        if (character == '\0')
            break;
        if (!((character >= 'A' && character <= 'Z')
              || (character >= '0' && character <= '9')))
            return false;
        hasCharacter = true;
    }
    return hasCharacter;
}

static uint16_t ax25_fcs(const uint8_t *data, const size_t length)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8U; bit++)
            crc = (crc & 1U) ? (uint16_t)((crc >> 1) ^ 0x8408U) :
                               (uint16_t)(crc >> 1);
    }
    return (uint16_t)~crc;
}

static void encode_address(uint8_t *frame, size_t *position,
                           const struct ax25_address *address, const bool last)
{
    for (size_t i = 0; i < AX25_CALLSIGN_LENGTH; i++) {
        char character = address->callsign[i];
        if (character == '\0')
            character = ' ';
        frame[(*position)++] = (uint8_t)character << 1;
    }

    frame[(*position)++] =
        (uint8_t)(0x60U | (address->ssid << 1)
                  | (address->repeated ? AX25_SSID_REPEATED : 0U)
                  | (last ? 1U : 0U));
}

static bool append_bit(uint8_t *output, const size_t capacity,
                       size_t *bit_position, const bool bit)
{
    if ((*bit_position >> 3) >= capacity)
        return false;

    if (bit)
        output[*bit_position >> 3] |= (uint8_t)(1U << (*bit_position & 7U));
    (*bit_position)++;
    return true;
}

static bool append_flag(uint8_t *output, const size_t capacity,
                        size_t *bit_position)
{
    for (uint8_t bit = 0; bit < 8U; bit++)
        if (!append_bit(output, capacity, bit_position,
                        ((AX25_FLAG >> bit) & 1U) != 0U))
            return false;
    return true;
}

static bool read_packed_bit(const uint8_t *data, const size_t position)
{
    return ((data[position >> 3] >> (position & 7U)) & 1U) != 0U;
}

static bool decode_address(const uint8_t *frame, const size_t length,
                           size_t *position, struct ax25_address *address,
                           bool *last)
{
    if (*position + 7U > length)
        return false;

    for (size_t i = 0; i < AX25_CALLSIGN_LENGTH; i++) {
        const char character = (char)(frame[(*position)++] >> 1);
        address->callsign[i] = character;
    }
    address->callsign[AX25_CALLSIGN_LENGTH] = '\0';
    for (size_t i = AX25_CALLSIGN_LENGTH; i > 0U; i--) {
        if (address->callsign[i - 1U] != ' ')
            break;
        address->callsign[i - 1U] = '\0';
    }

    const uint8_t ssid = frame[(*position)++];
    address->ssid = (ssid >> 1) & 0x0FU;
    address->repeated = (ssid & AX25_SSID_REPEATED) != 0U;
    *last = (ssid & 1U) != 0U;
    return true;
}

bool ax25_decode_ui(const uint8_t *frame, const size_t frame_capacity,
                    const size_t frame_bits, struct ax25_address *destination,
                    struct ax25_address *source, struct ax25_path *path,
                    uint8_t *information, const size_t information_capacity,
                    size_t *information_length)
{
    if ((information_length != NULL) && (information_capacity > 0U))
        *information_length = 0U;
    if ((frame == NULL) || (destination == NULL) || (source == NULL)
        || (information == NULL) || (information_length == NULL)
        || (frame_bits > frame_capacity * 8U) || (frame_bits < 64U))
        return false;

    for (uint8_t bit = 0; bit < 8U; bit++) {
        const bool expected = ((AX25_FLAG >> bit) & 1U) != 0U;
        if (read_packed_bit(frame, bit) != expected
            || read_packed_bit(frame, frame_bits - 8U + bit) != expected)
            return false;
    }

    const size_t body_start = 8U;
    const size_t body_end = frame_bits - 8U;
    uint8_t decoded[AX25_MAX_INFORMATION + 2U + 7U * (2U + AX25_MAX_PATH)];
    memset(decoded, 0, sizeof(decoded));
    size_t decoded_bits = 0U;
    uint8_t ones = 0U;

    for (size_t bit = body_start; bit < body_end; bit++) {
        const bool value = read_packed_bit(frame, bit);
        if (ones == 5U) {
            if (value)
                return false;
            ones = 0U;
            continue;
        }

        if (value)
            ones++;
        else
            ones = 0U;

        if (decoded_bits >= sizeof(decoded) * 8U)
            return false;
        if (value)
            decoded[decoded_bits >> 3] |= (uint8_t)(1U << (decoded_bits & 7U));
        decoded_bits++;
    }

    if ((decoded_bits & 7U) != 0U)
        return false;

    const size_t decoded_length = decoded_bits / 8U;
    size_t position = 0U;
    bool last = false;
    if (!decode_address(decoded, decoded_length, &position, destination, &last)
        || last
        || !decode_address(decoded, decoded_length, &position, source, &last))
        return false;

    // On the destination and the source that bit is the C bit, not H
    destination->repeated = false;
    source->repeated = false;

    struct ax25_path decodedPath;
    decodedPath.length = 0U;
    while (!last) {
        if (decodedPath.length >= AX25_MAX_PATH
            || !decode_address(decoded, decoded_length, &position,
                               &decodedPath.address[decodedPath.length], &last))
            return false;
        decodedPath.length++;
    }

    if ((position + 4U) > decoded_length
        || (decoded[position++] != AX25_CONTROL_UI)
        || (decoded[position++] != AX25_PID_NO_LAYER3))
        return false;

    const size_t payload_length = decoded_length - position - 2U;
    if (payload_length > information_capacity)
        return false;
    const uint16_t expected_fcs = ax25_fcs(decoded, decoded_length - 2U);
    const uint16_t actual_fcs = (uint16_t)decoded[decoded_length - 2U]
                              | ((uint16_t)decoded[decoded_length - 1U] << 8);
    if (expected_fcs != actual_fcs)
        return false;

    memcpy(information, decoded + position, payload_length);
    *information_length = payload_length;
    if (path != NULL)
        *path = decodedPath;
    return true;
}

bool ax25_encode_ui(const struct ax25_address *destination,
                    const struct ax25_address *source,
                    const struct ax25_address *path, const size_t path_length,
                    const uint8_t *information, const size_t information_length,
                    uint8_t *output, const size_t capacity, size_t *output_bits)
{
    uint8_t frame[AX25_MAX_INFORMATION + 2U + 7U * (2U + AX25_MAX_PATH)];
    size_t frame_length = 0U;

    if (output_bits != NULL)
        *output_bits = 0U;
    if ((destination == NULL) || (source == NULL) || (information == NULL)
        || (output == NULL) || (output_bits == NULL)
        || (path_length > AX25_MAX_PATH) || (information_length == 0U)
        || (information_length > AX25_MAX_INFORMATION)
        || !valid_address(destination) || !valid_address(source))
        return false;
    for (size_t i = 0; i < path_length; i++)
        if (!valid_address(&path[i]))
            return false;

    encode_address(frame, &frame_length, destination, false);
    encode_address(frame, &frame_length, source, path_length == 0U);
    for (size_t i = 0; i < path_length; i++)
        encode_address(frame, &frame_length, &path[i], i + 1U == path_length);

    frame[frame_length++] = AX25_CONTROL_UI;
    frame[frame_length++] = AX25_PID_NO_LAYER3;
    memcpy(frame + frame_length, information, information_length);
    frame_length += information_length;

    const uint16_t fcs = ax25_fcs(frame, frame_length);
    frame[frame_length++] = (uint8_t)fcs;
    frame[frame_length++] = (uint8_t)(fcs >> 8);

    memset(output, 0, capacity);
    size_t bit_position = 0U;
    if (!append_flag(output, capacity, &bit_position))
        return false;

    uint8_t ones = 0U;
    for (size_t i = 0; i < frame_length; i++) {
        for (uint8_t bit = 0; bit < 8U; bit++) {
            const bool value = ((frame[i] >> bit) & 1U) != 0U;
            if (!append_bit(output, capacity, &bit_position, value))
                return false;
            if (value) {
                ones++;
                if (ones == 5U) {
                    if (!append_bit(output, capacity, &bit_position, false))
                        return false;
                    ones = 0U;
                }
            } else {
                ones = 0U;
            }
        }
    }

    if (!append_flag(output, capacity, &bit_position))
        return false;
    *output_bits = bit_position;
    return true;
}