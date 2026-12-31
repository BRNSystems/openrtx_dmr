/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/beacon406.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Numbers and tables: C/S T.001, issue 4, revision 7. Bits are counted as
 * there: the first one after the frame synchronisation is number 25.
 */
#define FIRST_BIT 25U

/// Generator polynomials, their highest term first (B.1.1, B.1.2).
#define BCH1_POLY 0x26D9E3U  // 1001101101100111100011
#define BCH2_POLY 0x1539U    // 1010100111001

#define UNITS_PER_DEGREE 900 ///< Positions in steps of 4 seconds.
#define UNITS_PER_MINUTE 15
#define CANCELLED 0x1FAU     ///< In place of a latitude (A3.3.8.5).

/**
 * Codes of user protocols, bits 37 to 39 (table A1).
 */
enum userProtocol {
    USER_ORBITOGRAPHY = 0,
    USER_AVIATION = 1,
    USER_MARITIME = 2,
    USER_SERIAL = 3,
    USER_NATIONAL = 4,
    USER_CALLSIGN = 6,
    USER_TEST = 7,
};

/**
 * Codes of location protocols, bits 37 to 40 (table A1).
 */
enum locationProtocol {
    LOCATION_EPIRB_MMSI = 2,
    LOCATION_ELT_ADDRESS = 3,
    LOCATION_ELT_SERIAL = 4,
    LOCATION_ELT_OPERATOR = 5,
    LOCATION_EPIRB_SERIAL = 6,
    LOCATION_PLB_SERIAL = 7,
    LOCATION_NATIONAL_ELT = 8,
    LOCATION_ELT_TRACKING = 9,
    LOCATION_NATIONAL_EPIRB = 10,
    LOCATION_NATIONAL_PLB = 11,
    LOCATION_SHIP_ALERT = 12,
    LOCATION_RETURN_LINK = 13,
    LOCATION_TEST = 14,
    LOCATION_NATIONAL_TEST = 15,
};

/*
 * Number in the bits first to last, the first one highest.
 */
static uint32_t field(const uint8_t *msg, const size_t first, const size_t last)
{
    uint32_t value = 0;

    for (size_t i = first - FIRST_BIT; i <= (last - FIRST_BIT); i++)
        value = (value << 1) | ((msg[i / 8U] >> (7U - (i % 8U))) & 1U);

    return value;
}

static void setField(uint8_t *msg, const size_t first, const size_t last,
                     uint32_t value)
{
    for (size_t i = last - FIRST_BIT; i >= (first - FIRST_BIT); i--) {
        const uint8_t mask = 0x80U >> (i % 8U);
        msg[i / 8U] &= ~mask;
        if (value & 1U)
            msg[i / 8U] |= mask;
        value >>= 1;
        if (i == 0U)
            break;
    }
}

static void flipBit(uint8_t *msg, const size_t bit)
{
    msg[(bit - FIRST_BIT) / 8U] ^= 0x80U >> ((bit - FIRST_BIT) % 8U);
}

/*
 * Next power of x modulo the polynomial.
 */
static uint32_t nextPower(const uint32_t power, const uint32_t poly,
                          const uint32_t top)
{
    const uint32_t next = power << 1;
    return (next & top) ? (next ^ poly) : next;
}

/*
 * Correct up to two wrong bits of a code word. The codes could correct three
 * and two, but then noise would pass too often for a distress message.
 *
 * @param parity: number of parity bits.
 * @return wrong bits, -EBADMSG if there are more.
 */
static int correct(uint8_t *msg, const size_t first, const size_t last,
                   const uint32_t poly, const size_t parity)
{
    const uint32_t top = 1U << parity;
    uint32_t rest = 0;

    for (size_t bit = first; bit <= last; bit++) {
        rest = nextPower(rest, poly, top);
        rest ^= field(msg, bit, bit);
    }
    if (rest == 0U)
        return 0;

    uint32_t one = 1;
    for (size_t bit = last; bit >= first; bit--) {
        if (rest == one) {
            flipBit(msg, bit);
            return 1;
        }

        uint32_t two = one;
        for (size_t other = bit - 1U; other >= first; other--) {
            two = nextPower(two, poly, top);
            if (rest == (one ^ two)) {
                flipBit(msg, bit);
                flipBit(msg, other);
                return 2;
            }
        }
        one = nextPower(one, poly, top);
    }

    return -EBADMSG;
}

/*
 * Character of the modified Baudot code (table A3), '?' for no such one.
 */
static char baudot(const uint8_t code)
{
    static const char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ -/0123456789";
    static const uint8_t CODES[] = {
        0x38, 0x33, 0x2E, 0x32, 0x30, 0x36, 0x2B, 0x25, 0x2C, 0x3A,
        0x3E, 0x29, 0x27, 0x26, 0x23, 0x2D, 0x3D, 0x2A, 0x34, 0x21,
        0x3C, 0x2F, 0x39, 0x37, 0x35, 0x31, 0x24, 0x18, 0x17, 0x0D,
        0x1D, 0x19, 0x10, 0x0A, 0x01, 0x15, 0x1C, 0x0C, 0x03,
    };

    for (size_t i = 0; i < sizeof(CODES); i++) {
        if (CODES[i] == code)
            return LETTERS[i];
    }

    return '?';
}

/*
 * Text in the modified Baudot code, without the spaces around it.
 */
static void readText(const uint8_t *msg, size_t first, const size_t count,
                     char *text)
{
    size_t length = 0;

    for (size_t i = 0; i < count; i++) {
        const char c = baudot(field(msg, first, first + 5U));
        first += 6U;
        if ((c != ' ') || (length > 0U)) {
            text[length] = c;
            length++;
        }
    }
    while ((length > 0U) && (text[length - 1U] == ' '))
        length--;
    text[length] = '\0';
}

static void setMmsi(struct beacon406 *beacon, const uint32_t digits)
{
    sniprintf(beacon->owner, sizeof(beacon->owner), "%03u%06u",
              (unsigned)(beacon->country % 1000U),
              (unsigned)(digits % 1000000U));
}

static void setAddress(struct beacon406 *beacon, const uint32_t address)
{
    sniprintf(beacon->owner, sizeof(beacon->owner), "%06X",
              (unsigned)(address & 0xFFFFFFU));
}

static void setSerial(struct beacon406 *beacon, const uint32_t serial)
{
    sniprintf(beacon->owner, sizeof(beacon->owner), "S%u",
              (unsigned)(serial & 0xFFFFFU));
}

/*
 * Serial user protocol: the kind is in bits 40 to 42 (A2.5).
 */
static void readSerialUser(const uint8_t *msg, struct beacon406 *beacon)
{
    switch (field(msg, 40, 42)) {
        case 0:
        case 1:
            beacon->kind = BEACON406_ELT;
            break;
        case 2:
        case 4:
            beacon->kind = BEACON406_EPIRB;
            break;
        case 3:
            beacon->kind = BEACON406_ELT;
            setAddress(beacon, field(msg, 44, 67));
            return;
        case 6:
            beacon->kind = BEACON406_PLB;
            break;
        default:
            return;
    }
    setSerial(beacon, field(msg, 44, 63));
}

static void readUser(const uint8_t *msg, struct beacon406 *beacon)
{
    char *owner = beacon->owner;

    switch (field(msg, 37, 39)) {
        case USER_MARITIME:
            beacon->kind = BEACON406_EPIRB;
            readText(msg, 40, 6, owner);
            // Six digits are the end of an MMSI (A2.2)
            if (strspn(owner, "0123456789") == 6U)
                setMmsi(beacon, strtoul(owner, NULL, 10));
            break;

        case USER_CALLSIGN:
            beacon->kind = BEACON406_EPIRB;
            readText(msg, 40, 4, owner);
            // Three more digits, ten for a space (A2.3)
            for (size_t bit = 64; bit < 76U; bit += 4U) {
                const uint32_t digit = field(msg, bit, bit + 3U);
                const size_t length = strlen(owner);
                if (digit > 9U)
                    break;
                owner[length] = '0' + digit;
                owner[length + 1U] = '\0';
            }
            break;

        case USER_AVIATION:
            beacon->kind = BEACON406_ELT;
            readText(msg, 40, 7, owner);
            break;

        case USER_SERIAL:
            readSerialUser(msg, beacon);
            break;

        case USER_TEST:
        case USER_ORBITOGRAPHY: // Beacons that check the satellites
            beacon->test = true;
            break;

        default:
            break;
    }
}

/*
 * A beacon that an aircraft in trouble turns on in flight (A3.3.8).
 */
static void readTracking(const uint8_t *msg, struct beacon406 *beacon)
{
    const uint32_t identity = field(msg, 43, 66);

    beacon->kind = BEACON406_ELT;
    if ((identity == 0U) || (identity == 0xFFFFFFU))
        beacon->test = true;
    else if (field(msg, 41, 42) == 0U)
        setAddress(beacon, identity);
    if (field(msg, 67, 75) == CANCELLED)
        beacon->cancelled = true;
}

static void readLocation(const uint8_t *msg, struct beacon406 *beacon)
{
    static const uint8_t RETURN_LINK_KINDS[] = {
        BEACON406_ELT,
        BEACON406_EPIRB,
        BEACON406_PLB,
        BEACON406_OTHER,
    };

    switch (field(msg, 37, 40)) {
        case LOCATION_EPIRB_MMSI:
            beacon->kind = BEACON406_EPIRB;
            setMmsi(beacon, field(msg, 41, 60));
            break;
        case LOCATION_SHIP_ALERT:
            beacon->kind = BEACON406_SHIP_ALERT;
            setMmsi(beacon, field(msg, 41, 60));
            break;
        case LOCATION_ELT_ADDRESS:
            beacon->kind = BEACON406_ELT;
            setAddress(beacon, field(msg, 41, 64));
            break;
        case LOCATION_ELT_SERIAL:
            beacon->kind = BEACON406_ELT;
            setSerial(beacon, field(msg, 51, 64));
            break;
        case LOCATION_EPIRB_SERIAL:
            beacon->kind = BEACON406_EPIRB;
            setSerial(beacon, field(msg, 51, 64));
            break;
        case LOCATION_PLB_SERIAL:
            beacon->kind = BEACON406_PLB;
            setSerial(beacon, field(msg, 51, 64));
            break;
        case LOCATION_ELT_TRACKING:
            readTracking(msg, beacon);
            break;
        case LOCATION_NATIONAL_ELT:
        case LOCATION_ELT_OPERATOR:
            beacon->kind = BEACON406_ELT;
            break;
        case LOCATION_NATIONAL_EPIRB:
            beacon->kind = BEACON406_EPIRB;
            break;
        case LOCATION_NATIONAL_PLB:
            beacon->kind = BEACON406_PLB;
            break;
        case LOCATION_RETURN_LINK:
            beacon->kind = RETURN_LINK_KINDS[field(msg, 41, 42)];
            beacon->test = beacon->test || (field(msg, 41, 42) == 3U);
            break;
        case LOCATION_TEST:
        case LOCATION_NATIONAL_TEST:
            beacon->test = true;
            break;
        default:
            break;
    }
}

/**
 * Where a coordinate is in a message, and its finer part in a long one. A
 * coordinate has its sign first, a finer part too: 1 adds, 0 takes away.
 */
struct coordinate {
    uint16_t minuteUnits; ///< Value of the last bit, 4 seconds.
    uint8_t first;        ///< Bit of the sign.
    uint8_t last;         ///< Last bit of the degrees and minutes.
    uint8_t minuteBits;   ///< Of them, the last ones that are not degrees.
    uint8_t fineFirst;    ///< Bit of the sign of the finer part, 0: none.
    uint8_t fineLast;     ///< Its last bit; the last 4 are 4 seconds each.
};

/**
 * The two coordinates of a protocol.
 */
struct layout {
    struct coordinate lat;
    struct coordinate lon;
};

// Figure A8: quarters of a degree, then 5 bits of minutes
static const struct layout STANDARD = {
    .lat = { 225, 65, 74, 2, 113, 122 },
    .lon = { 225, 75, 85, 2, 123, 132 },
};
// Figure A9: 2 minutes, then 2 bits of minutes
static const struct layout NATIONAL = {
    .lat = { 30, 59, 71, 5, 113, 119 },
    .lon = { 30, 72, 85, 5, 120, 126 },
};
// Figures A10 and A11: half degrees, then 4 bits of minutes
static const struct layout RETURN_LINK = {
    .lat = { 450, 67, 75, 1, 115, 123 },
    .lon = { 450, 76, 85, 1, 124, 132 },
};
// Figure A7: 4 minutes
static const struct layout USER = {
    .lat = { 60, 108, 119, 4, 0, 0 },
    .lon = { 60, 120, 132, 4, 0, 0 },
};

/*
 * Layout of the location protocols.
 */
static const struct layout *layoutOf(const uint8_t *msg)
{
    switch (field(msg, 37, 40)) {
        case LOCATION_NATIONAL_ELT:
        case LOCATION_NATIONAL_EPIRB:
        case LOCATION_NATIONAL_PLB:
        case LOCATION_NATIONAL_TEST:
            return &NATIONAL;
        case LOCATION_RETURN_LINK:
        case LOCATION_ELT_TRACKING:
            return &RETURN_LINK;
        default:
            return &STANDARD;
    }
}

/*
 * Read a coordinate.
 *
 * @param fine: the finer part is there.
 * @param limit: highest number of degrees.
 * @param value: filled with microdegrees.
 * @return false if there is none.
 */
static bool readCoordinate(const uint8_t *msg, const struct coordinate *c,
                           const bool fine, const int32_t limit, int32_t *value)
{
    const uint32_t raw = field(msg, c->first + 1U, c->last);
    const int32_t degrees = raw >> c->minuteBits;
    const int32_t rest = raw & ((1U << c->minuteBits) - 1U);
    if (degrees > limit)
        return false; // All ones: no position (A3.2)

    int32_t units = (degrees * UNITS_PER_DEGREE) + (rest * c->minuteUnits);
    if (fine && (c->fineFirst != 0U)) {
        const uint32_t part = field(msg, c->fineFirst + 1U, c->fineLast);
        const int32_t offset = ((part >> 4) * UNITS_PER_MINUTE) + (part & 15U);
        const bool none = (part == 15U); // Its default (A3.2)
        if (!none)
            units += field(msg, c->fineFirst, c->fineFirst) ? offset : -offset;
    }

    *value = (int32_t)(((int64_t)units * 1000000) / UNITS_PER_DEGREE);
    if (field(msg, c->first, c->first))
        *value = -*value;
    return true;
}

/*
 * The identity: bits 26 to 85, without the position in them (A3.2).
 */
static void readId(const uint8_t *msg, const bool user,
                   struct beacon406 *beacon)
{
    uint8_t copy[BEACON406_BYTES];

    memcpy(copy, msg, sizeof(copy));
    if (!user) {
        const struct layout *l = layoutOf(msg);
        const struct coordinate *parts[] = { &l->lat, &l->lon };
        for (size_t i = 0; i < 2U; i++) {
            const uint8_t first = parts[i]->first;
            const uint8_t last = parts[i]->last;
            setField(copy, first, last, (1U << (last - first)) - 1U);
            // Minutes of 2 are zeros
            if (l == &NATIONAL)
                setField(copy, last - 4U, last, 0U);
        }
    }

    for (size_t i = 0; i < (BEACON406_ID_SIZE - 1U); i++) {
        const uint32_t digit = field(copy, 26U + (4U * i), 29U + (4U * i));
        beacon->id[i] = "0123456789ABCDEF"[digit];
    }
    beacon->id[BEACON406_ID_SIZE - 1U] = '\0';
}

int beacon406_decode(uint8_t bits[BEACON406_BYTES], const bool selfTest,
                     struct beacon406 *beacon)
{
    const int wrong = correct(bits, 25, 106, BCH1_POLY, 21);
    if (wrong < 0)
        return wrong;

    // A second part that fails may only cost the position if the rest is sure
    const bool longMessage = (field(bits, 25, 25) == 1U);
    const bool more = longMessage
                   && (correct(bits, 107, 144, BCH2_POLY, 12) >= 0);
    if (longMessage && !more && (wrong > 0))
        return -EBADMSG;

    memset(beacon, 0, sizeof(*beacon));
    beacon->test = selfTest;
    beacon->country = field(bits, 27, 36);
    const bool user = (field(bits, 26, 26) == 1U);
    readId(bits, user, beacon);

    const struct layout *l = &USER;
    if (user) {
        readUser(bits, beacon);
        if (!more)
            return 0;
    } else {
        readLocation(bits, beacon);
        l = layoutOf(bits);
    }

    // The national protocols tell whether the finer part is there (A3.3.6)
    const bool fine = more && ((l != &NATIONAL) || field(bits, 110, 110));
    beacon->hasPosition =
        readCoordinate(bits, &l->lat, fine, 90, &beacon->latitude)
        && readCoordinate(bits, &l->lon, fine, 180, &beacon->longitude);

    return 0;
}

/*
 * Degrees and tenths of minutes.
 */
static void split(const int32_t value, unsigned int out[3])
{
    const uint32_t tenths = (((uint32_t)labs(value) * 6U) + 5000U) / 10000U;

    out[0] = tenths / 600U;
    out[1] = (tenths / 10U) % 60U;
    out[2] = tenths % 10U;
}

void beacon406_describe(const struct beacon406 *beacon, char *text,
                        const size_t size)
{
    static const char *const KINDS[] = {
        [BEACON406_OTHER] = "beacon",    [BEACON406_ELT] = "ELT",
        [BEACON406_EPIRB] = "EPIRB",     [BEACON406_PLB] = "PLB",
        [BEACON406_SHIP_ALERT] = "ship",
    };

    const char *start = beacon->cancelled ? "Cancelled" : "Distress";
    if (beacon->test)
        start = "TEST";
    const int length = sniprintf(text, size, "%s %s %s, country %u", start,
                                 KINDS[beacon->kind], beacon->id,
                                 beacon->country);
    if (!beacon->hasPosition || (length < 0) || ((size_t)length >= size))
        return;

    unsigned int lat[3];
    unsigned int lon[3];
    split(beacon->latitude, lat);
    split(beacon->longitude, lon);
    sniprintf(text + length, size - length, ", %u %02u.%u%c %u %02u.%u%c",
              lat[0], lat[1], lat[2], (beacon->latitude < 0) ? 'S' : 'N',
              lon[0], lon[1], lon[2], (beacon->longitude < 0) ? 'W' : 'E');
}
