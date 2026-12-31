/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/rs41.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#include "core/crc.h"
#include "core/reed_solomon.h"
#include "core/utils.h"

#define MASK_BYTES 64U
#define TYPE_LONG 0xF0U ///< Type byte of a long frame, 0x0F of a short one.
#define WORDS 2U        ///< Interleaved Reed-Solomon code words.
#define FIRST_ROOT 0U   ///< First root of the generator, as an exponent.
#define CRC_START 0xFFFFU
#define CRC_BYTES 2U
#define BLOCK_HEAD 2U    ///< Id and length before the data of a block.

#define STATUS_BYTES 16U ///< Bytes used of the status block.
#define STATUS_SERIAL 2U
#define STATUS_BATTERY 10U
#define STATUS_FLAGS 13U
#define STATUS_CRYPTO 15U
#define FLAG_IN_FLIGHT 0x01U
#define FLAG_FALLING 0x02U
#define CRYPTO_FIRST 3U  ///< Encryption modes 3 and 4 are encrypted.

#define GPSPOS_BYTES 19U ///< Bytes used of the position block.
#define GPSPOS_VELOCITY 12U
#define GPSPOS_SATELLITES 18U

// WGS 84, NGA.STND.0036
#define EARTH_A 6378137.0f       ///< Semi-major axis, m.
#define EARTH_B 6356752.314f     ///< Semi-minor axis, m.
#define EARTH_E2 0.00669437999f  ///< First eccentricity, squared.
#define EARTH_EP2 0.00673949674f ///< Second eccentricity, squared.
#define ALTITUDE_MIN (-1000)     ///< Lowest height believed, m.
#define ALTITUDE_MAX 60000       ///< Highest height believed, m.
#define CM_PER_M 100.0f
#define DEG_PER_RAD 57.2957795f
#define MICRODEG_PER_RAD 57295779.5f

const uint8_t rs41_header[RS41_HEADER_BYTES] = {
    0x10, 0xB6, 0xCA, 0x11, 0x22, 0x96, 0x12, 0xF8,
};

static const uint8_t mask[MASK_BYTES] = {
    0x96, 0x83, 0x3E, 0x51, 0xB1, 0x49, 0x08, 0x98, 0x32, 0x05, 0x59,
    0x0E, 0xF9, 0x44, 0xC6, 0x26, 0x21, 0x60, 0xC2, 0xEA, 0x79, 0x5D,
    0x6D, 0xA1, 0x54, 0x69, 0x47, 0x0C, 0xDC, 0xE8, 0x5C, 0xF1, 0xF7,
    0x76, 0x82, 0x7F, 0x07, 0x99, 0xA2, 0x2C, 0x93, 0x7C, 0x30, 0x63,
    0xF5, 0x10, 0x2E, 0x61, 0xD0, 0xBC, 0xB4, 0xB6, 0x06, 0xAA, 0xF4,
    0x23, 0x78, 0x6E, 0x3B, 0xAE, 0xBF, 0x7B, 0x4C, 0xC1,
};

void rs41_mask(uint8_t *frame, const size_t length)
{
    for (size_t i = 0U; i < length; i++)
        frame[i] ^= mask[i % MASK_BYTES];
}

size_t rs41_frameLength(const uint8_t type)
{
    const uint8_t wrong = type ^ mask[RS41_TYPE_OFFSET % MASK_BYTES]
                        ^ TYPE_LONG;
    uint8_t count = 0U;

    // The two types are the complement of each other
    for (uint8_t bits = wrong; bits != 0U; bits >>= 1)
        count += bits & 1U;

    return (count < 4U) ? RS41_LONG_BYTES : RS41_FRAME_BYTES;
}

/*
 * Correct one of the two code words. Its highest coefficient is the last byte
 * of the frame, so it is put together backwards.
 */
static void correctWord(uint8_t *frame, const size_t length, const size_t word)
{
    uint8_t block[RS_BLOCK_MAX];
    uint8_t *body = frame + RS41_TYPE_OFFSET + word;
    uint8_t *parity = frame + RS41_PARITY_OFFSET + (word * RS41_PARITY_BYTES);
    const size_t count = (length - RS41_TYPE_OFFSET) / WORDS;

    for (size_t i = 0U; i < count; i++)
        block[count - 1U - i] = body[i * WORDS];
    for (size_t i = 0U; i < RS41_PARITY_BYTES; i++)
        block[count + RS41_PARITY_BYTES - 1U - i] = parity[i];

    if (rs_decode(block, count + RS41_PARITY_BYTES, RS41_PARITY_BYTES,
                  FIRST_ROOT, 0U)
        <= 0)
        return;

    for (size_t i = 0U; i < count; i++)
        body[i * WORDS] = block[count - 1U - i];
}

bool rs41_setPosition(const int32_t ecef[3], const int16_t velocity[3],
                      struct sondeData *data)
{
    const float x = (float)ecef[0] / CM_PER_M;
    const float y = (float)ecef[1] / CM_PER_M;
    const float z = (float)ecef[2] / CM_PER_M;
    const float p = sqrtf((x * x) + (y * y)); // From the axis of the earth

    data->hasPosition = 0;
    if ((p + fabsf(z)) < EARTH_B)
        return false;

    // Bowring's formula
    const float theta = atan2f(z * EARTH_A, p * EARTH_B);
    const float st = sinf(theta);
    const float ct = cosf(theta);
    const float phi = atan2f(z + (EARTH_EP2 * EARTH_B * st * st * st),
                             p - (EARTH_E2 * EARTH_A * ct * ct * ct));
    const float lambda = atan2f(y, x);
    const float sp = sinf(phi);
    const float cp = cosf(phi);
    const float sl = sinf(lambda);
    const float cl = cosf(lambda);

    // Holds at the poles too: a^2 / N = a sqrt(1 - e^2 sin^2)
    const float altitude = (p * cp) + (z * sp)
                         - (EARTH_A * sqrtf(1.0f - (EARTH_E2 * sp * sp)));
    if ((altitude < (float)ALTITUDE_MIN) || (altitude > (float)ALTITUDE_MAX))
        return false;

    const float vx = (float)velocity[0];
    const float vy = (float)velocity[1];
    const float vz = (float)velocity[2];
    const float out = (vx * cl) + (vy * sl); // Away from the axis
    const float north = (vz * cp) - (out * sp);
    const float east = (vy * cl) - (vx * sl);
    float heading = atan2f(east, north) * DEG_PER_RAD;
    if (heading < 0.0f)
        heading += 360.0f;

    data->latitude = (int32_t)lroundf(phi * MICRODEG_PER_RAD);
    data->longitude = (int32_t)lroundf(lambda * MICRODEG_PER_RAD);
    data->altitude = (int32_t)lroundf(altitude);
    data->climb = (int16_t)((out * cp) + (vz * sp));
    data->speed = (uint16_t)sqrtf((north * north) + (east * east));
    data->heading = (uint16_t)heading;
    data->hasPosition = 1;
    return true;
}

static void readStatus(const uint8_t *block, struct sondeData *data)
{
    data->number = getLe16(block);
    memcpy(data->serial, block + STATUS_SERIAL, SONDE_SERIAL_LENGTH);
    data->serial[SONDE_SERIAL_LENGTH] = '\0';
    data->battery = block[STATUS_BATTERY];
    data->inFlight = (block[STATUS_FLAGS] & FLAG_IN_FLIGHT) ? 1 : 0;
    data->falling = (block[STATUS_FLAGS] & FLAG_FALLING) ? 1 : 0;
    data->encrypted = (block[STATUS_CRYPTO] >= CRYPTO_FIRST) ? 1 : 0;
}

static void readPosition(const uint8_t *block, struct sondeData *data)
{
    int32_t ecef[3];
    int16_t velocity[3];

    for (size_t i = 0U; i < 3U; i++) {
        ecef[i] = (int32_t)getLe32(block + (i * sizeof(int32_t)));
        velocity[i] =
            (int16_t)getLe16(block + GPSPOS_VELOCITY + (i * sizeof(int16_t)));
    }

    data->satellites = block[GPSPOS_SATELLITES];
    rs41_setPosition(ecef, velocity, data);
}

/*
 * Serial numbers are capital letters and digits.
 */
static bool serialValid(const char *serial)
{
    for (size_t i = 0U; i < SONDE_SERIAL_LENGTH; i++) {
        const char c = serial[i];
        if (((c < '0') || (c > '9')) && ((c < 'A') || (c > 'Z')))
            return false;
    }

    return true;
}

int rs41_decode(uint8_t *frame, const size_t length, struct sondeData *data)
{
    memset(data, 0, sizeof(*data));
    if ((length != RS41_FRAME_BYTES) && (length != RS41_LONG_BYTES))
        return -EINVAL;

    rs41_mask(frame, length);
    for (size_t word = 0U; word < WORDS; word++)
        correctWord(frame, length, word);

    size_t pos = RS41_BLOCKS_OFFSET;
    while ((pos + BLOCK_HEAD + CRC_BYTES) <= length) {
        const uint8_t id = frame[pos];
        const size_t size = frame[pos + 1U];
        const uint8_t *block = frame + pos + BLOCK_HEAD;

        pos += BLOCK_HEAD + size + CRC_BYTES;
        if (pos > length)
            break;
        if (crc_ccittUpdate(CRC_START, block, size) != getLe16(block + size))
            continue;
        if ((id == RS41_BLOCK_STATUS) && (size >= STATUS_BYTES))
            readStatus(block, data);
        else if ((id == RS41_BLOCK_GPSPOS) && (size >= GPSPOS_BYTES))
            readPosition(block, data);
    }

    return serialValid(data->serial) ? 0 : -EBADMSG;
}
