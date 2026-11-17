/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Token layout from the LRRP decoders of ok-dmrlib
 * (https://github.com/OK-DMR/ok-dmrlib, motorola/lrrp.py, motorola/mbxml.py)
 * and the encoder of RadioFoundry, which BrandMeister accepts
 * (https://github.com/RadioFoundry/RadioFoundry, core/dmr/dmrLrrp.c). The
 * decoder is tested against reports captured by ok-dmrlib.
 */

#include "protocols/data/dmr_lrrp.h"
#include <stdlib.h>
#include <string.h>

#define UDEG_90 90000000LL   ///< 90 degrees, in millionths.
#define UDEG_180 180000000LL ///< 180 degrees, in millionths.
#define RADIUS_M 10          ///< Accuracy sent, without a better estimate.
#define UINTVAR_MAX_BYTES 5

/* Documents: the odd ones carry no constant data table */
enum lrrpDocument {
    DOC_IMMEDIATE_REPORT = 0x06,
    DOC_IMMEDIATE_REPORT_NCDT = 0x07,
    DOC_TRIGGERED_REPORT = 0x0C,
    DOC_TRIGGERED_REPORT_NCDT = 0x0D,
    DOC_UNSOLICITED_REPORT = 0x12,
    DOC_UNSOLICITED_REPORT_NCDT = 0x13,
};

/* Tokens of reports */
enum lrrpToken {
    TOK_REQUEST_ID = 0x22,     ///< Length, then octets.
    TOK_REQUEST_ID_1 = 0x23,   ///< One octet.
    TOK_REQUEST_ID_INT = 0x24, ///< Uintvar.
    TOK_INFO_TIME = 0x34,      ///< Five octets.
    TOK_PROTOCOL_VERSION = 0x36,
    TOK_RESULT = 0x37,         ///< Uintvar result code.
    TOK_RESULT_OK = 0x38,
    TOK_RESULT_ERROR = 0x39,   ///< Uintvar result code.
    TOK_CIRCLE_2D = 0x51,      ///< Lat, lon, radius.
    TOK_CIRCLE_3D = 0x54,      ///< Lat, lon, radius, altitude, its accuracy.
    TOK_CIRCLE_3D_ALT = 0x55,
    TOK_DIRECTION = 0x56,      ///< One octet, degrees / 2.
    TOK_LEV_CONF = 0x65,       ///< One octet.
    TOK_POINT_2D = 0x66,       ///< Lat, lon.
    TOK_POINT_3D = 0x69,       ///< Lat, lon, altitude.
    TOK_POINT_3D_ACC = 0x6A,   ///< Lat, lon, altitude, its accuracy.
    TOK_UNKNOWN_UINT8 = 0x6B,  ///< One octet.
    TOK_SPEED_HOR = 0x6C,      ///< Ufloatvar, m/s.
    TOK_SPEED_VRT = 0x70,      ///< Sfloatvar, m/s.
};

/* The request ID of reports nobody asked for: any fixed one */
static const uint8_t REPORT_ID[] = { 0x00, 0x00, 0x00, 0x01 };

static size_t putUintvar(uint8_t *out, uint32_t value)
{
    uint8_t tmp[UINTVAR_MAX_BYTES];
    size_t n = 0;

    do {
        tmp[n++] = value & 0x7F;
        value >>= 7;
    } while (value != 0);

    for (size_t i = 0; i < n; i++)
        out[i] = tmp[n - 1 - i] | ((i < (n - 1)) ? 0x80 : 0x00);

    return n;
}

static void put32(uint8_t *out, const uint32_t value)
{
    for (size_t i = 0; i < 4; i++)
        out[i] = (value >> (24 - (8 * i))) & 0xFF;
}

/*
 * Latitude: sign and magnitude, 2^31 for 90 degrees.
 */
static uint32_t latitudeRaw(const int32_t udeg)
{
    uint64_t mag = llabs((long long)udeg);
    uint64_t raw = ((mag << 31) + (UDEG_90 / 2)) / UDEG_90;

    if (raw > 0x7FFFFFFF)
        raw = 0x7FFFFFFF;
    if ((udeg < 0) && (raw != 0))
        raw |= 0x80000000;

    return (uint32_t)raw;
}

/*
 * Longitude: two's complement, 2^31 for 180 degrees.
 */
static uint32_t longitudeRaw(const int32_t udeg)
{
    uint64_t mag = llabs((long long)udeg);
    uint64_t raw = ((mag << 31) + (UDEG_180 / 2)) / UDEG_180;

    if (raw > 0x7FFFFFFF)
        raw = (udeg < 0) ? 0x80000000 : 0x7FFFFFFF;

    return (udeg < 0) ? (uint32_t)(-(int64_t)raw) : (uint32_t)raw;
}

static int32_t latitudeOf(const uint32_t raw)
{
    int64_t mag = (((int64_t)(raw & 0x7FFFFFFF) * UDEG_90) + (1LL << 30)) >> 31;
    return (raw & 0x80000000) ? (int32_t)-mag : (int32_t)mag;
}

static int32_t longitudeOf(const uint32_t raw)
{
    int64_t value = (int64_t)(int32_t)raw * UDEG_180;
    int64_t half = (value < 0) ? -(1LL << 30) : (1LL << 30);
    return (int32_t)((value + half) / (1LL << 31));
}

size_t dmrLrrp_encodeReport(const struct dmrPosition *pos, uint8_t *doc)
{
    uint8_t tokens[DMR_LRRP_DOC_MAX];
    size_t n = 0;

    tokens[n++] = TOK_REQUEST_ID;
    n += putUintvar(&tokens[n], sizeof(REPORT_ID));
    memcpy(&tokens[n], REPORT_ID, sizeof(REPORT_ID));
    n += sizeof(REPORT_ID);

    if (pos->year != 0) {
        uint64_t t = ((uint64_t)pos->year << 26) | ((uint64_t)pos->month << 22)
                   | ((uint64_t)pos->day << 17) | ((uint64_t)pos->hour << 12)
                   | ((uint64_t)pos->minute << 6) | pos->second;

        tokens[n++] = TOK_INFO_TIME;
        for (int i = 4; i >= 0; i--)
            tokens[n++] = (t >> (8 * i)) & 0xFF;
    }

    tokens[n++] = TOK_CIRCLE_2D;
    put32(&tokens[n], latitudeRaw(pos->latitude));
    put32(&tokens[n + 4], longitudeRaw(pos->longitude));
    n += 8;
    n += putUintvar(&tokens[n], RADIUS_M);
    tokens[n++] = 0x00; // No fraction

    if (pos->speed != DMR_LRRP_UNKNOWN) {
        // m/s in 1/128: km/h * 128 / 3.6
        uint32_t mps128 = ((uint32_t)pos->speed * 320 + 4) / 9;
        tokens[n++] = TOK_SPEED_HOR;
        n += putUintvar(&tokens[n], mps128 >> 7);
        tokens[n++] = mps128 & 0x7F;
    }

    if (pos->course != DMR_LRRP_UNKNOWN) {
        tokens[n++] = TOK_DIRECTION;
        tokens[n++] = (pos->course % 360) / 2;
    }

    size_t len = putUintvar(doc, DOC_TRIGGERED_REPORT_NCDT);
    len += putUintvar(&doc[len], n);
    memcpy(&doc[len], tokens, n);
    return len + n;
}

/*
 * Reader of a document, which stops at its end or at an error.
 */
struct reader {
    const uint8_t *data;
    size_t pos;
    size_t end;
    bool error;
};

static uint8_t readByte(struct reader *r)
{
    if (r->pos >= r->end) {
        r->error = true;
        return 0;
    }

    return r->data[r->pos++];
}

static uint32_t readUintvar(struct reader *r)
{
    uint32_t value = 0;

    for (size_t i = 0; i < UINTVAR_MAX_BYTES; i++) {
        uint8_t b = readByte(r);
        value = (value << 7) | (b & 0x7F);
        if ((b & 0x80) == 0)
            return value;
    }

    r->error = true;
    return 0;
}

static uint32_t read32(struct reader *r)
{
    uint32_t value = 0;

    for (size_t i = 0; i < 4; i++)
        value = (value << 8) | readByte(r);

    return value;
}

static void skip(struct reader *r, const size_t count)
{
    for (size_t i = 0; i < count; i++)
        readByte(r);
}

/*
 * A float variable: integer part, then fraction in 1/128.
 */
static uint32_t readFloat128(struct reader *r)
{
    uint32_t integer = readUintvar(r);
    uint32_t fraction = readUintvar(r);
    return (integer << 7) | (fraction & 0x7F);
}

static void readPoint(struct reader *r, struct dmrPosition *pos)
{
    pos->latitude = latitudeOf(read32(r));
    pos->longitude = longitudeOf(read32(r));
}

static void readTime(struct reader *r, struct dmrPosition *pos)
{
    uint64_t t = 0;

    for (size_t i = 0; i < 5; i++)
        t = (t << 8) | readByte(r);

    pos->year = (t >> 26) & 0x3FFF;
    pos->month = (t >> 22) & 0x0F;
    pos->day = (t >> 17) & 0x1F;
    pos->hour = (t >> 12) & 0x1F;
    pos->minute = (t >> 6) & 0x3F;
    pos->second = t & 0x3F;
}

/*
 * One token: returns false at a token it does not know, the rest skipped.
 */
static bool readToken(struct reader *r, struct dmrPosition *pos, bool *found)
{
    uint32_t token = readUintvar(r);

    switch (token) {
        case TOK_REQUEST_ID:
            skip(r, readUintvar(r));
            break;
        case TOK_DIRECTION:
            pos->course = 2 * readByte(r);
            break;
        case TOK_REQUEST_ID_1:
        case TOK_LEV_CONF:
        case TOK_UNKNOWN_UINT8:
            readByte(r);
            break;
        case TOK_REQUEST_ID_INT:
        case TOK_PROTOCOL_VERSION:
        case TOK_RESULT:
        case TOK_RESULT_ERROR:
            readUintvar(r);
            break;
        case TOK_RESULT_OK:
            break;
        case TOK_INFO_TIME:
            readTime(r, pos);
            break;
        case TOK_POINT_2D:
            readPoint(r, pos);
            *found = true;
            break;
        case TOK_CIRCLE_2D:
            readPoint(r, pos);
            readFloat128(r); // Radius
            *found = true;
            break;
        case TOK_POINT_3D:
            readPoint(r, pos);
            readFloat128(r); // Altitude
            *found = true;
            break;
        case TOK_POINT_3D_ACC:
            readPoint(r, pos);
            readFloat128(r); // Altitude
            readFloat128(r); // Its accuracy
            *found = true;
            break;
        case TOK_CIRCLE_3D:
        case TOK_CIRCLE_3D_ALT:
            readPoint(r, pos);
            readFloat128(r); // Radius
            readFloat128(r); // Altitude
            readFloat128(r); // Its accuracy
            *found = true;
            break;
        case TOK_SPEED_HOR:
            // m/s in 1/128 to km/h: * 3.6 / 128
            pos->speed = (uint16_t)((readFloat128(r) * 9 + 160) / 320);
            break;
        case TOK_SPEED_VRT:
            readFloat128(r);
            break;
        default:
            return false;
    }

    return true;
}

bool dmrLrrp_decodeReport(const uint8_t *doc, const size_t len,
                          struct dmrPosition *pos)
{
    struct reader r = { .data = doc, .pos = 0, .end = len, .error = false };
    bool found = false;

    memset(pos, 0x00, sizeof(*pos));
    pos->speed = DMR_LRRP_UNKNOWN;
    pos->course = DMR_LRRP_UNKNOWN;

    uint32_t id = readUintvar(&r);
    uint32_t docLen = readUintvar(&r);
    bool report = (id == DOC_IMMEDIATE_REPORT)
               || (id == DOC_IMMEDIATE_REPORT_NCDT)
               || (id == DOC_TRIGGERED_REPORT)
               || (id == DOC_TRIGGERED_REPORT_NCDT)
               || (id == DOC_UNSOLICITED_REPORT)
               || (id == DOC_UNSOLICITED_REPORT_NCDT);
    if (r.error || (report == false))
        return false;

    // A document cut short ends with the datagram
    if (docLen < (r.end - r.pos))
        r.end = r.pos + docLen;

    while ((r.pos < r.end) && (r.error == false)) {
        if (readToken(&r, pos, &found) == false)
            break;
    }

    return found && (r.error == false);
}

/*
 * Writer of a string, which truncates it to the size of its buffer.
 */
struct writer {
    char *out;
    size_t size;
    size_t len;
};

static void putChar(struct writer *w, const char c)
{
    if ((w->len + 1) < w->size)
        w->out[w->len++] = c;

    w->out[w->len] = '\0';
}

static void putText(struct writer *w, const char *text)
{
    for (size_t i = 0; text[i] != '\0'; i++)
        putChar(w, text[i]);
}

static void putUint(struct writer *w, uint32_t value, const size_t minDigits)
{
    char digits[10];
    size_t n = 0;

    do {
        digits[n++] = '0' + (value % 10);
        value /= 10;
    } while ((value != 0) || (n < minDigits));

    while (n > 0)
        putChar(w, digits[--n]);
}

/*
 * Degrees with five decimals, then the hemisphere.
 */
static void putCoordinate(struct writer *w, const int32_t udeg,
                          const char positive, const char negative)
{
    uint32_t mag = (udeg < 0) ? (uint32_t)(-(int64_t)udeg) : (uint32_t)udeg;

    putUint(w, mag / 1000000, 1);
    putChar(w, '.');
    putUint(w, (mag % 1000000) / 10, 5);
    putChar(w, (udeg < 0) ? negative : positive);
}

/*
 * Without printf: this runs on the rtx thread, whose stack printf overflows.
 */
void dmrLrrp_format(const struct dmrPosition *pos, char *out, const size_t size)
{
    struct writer w = { .out = out, .size = size, .len = 0 };

    out[0] = '\0';
    putCoordinate(&w, pos->latitude, 'N', 'S');
    putChar(&w, ' ');
    putCoordinate(&w, pos->longitude, 'E', 'W');

    if (pos->speed != DMR_LRRP_UNKNOWN) {
        putChar(&w, ' ');
        putUint(&w, pos->speed, 1);
        putText(&w, "km/h");
    }

    if (pos->course != DMR_LRRP_UNKNOWN) {
        putChar(&w, ' ');
        putUint(&w, pos->course, 1);
        putText(&w, "deg");
    }
}

uint32_t dmrLrrp_aprsGateway(const uint32_t id)
{
    if ((id < 1000000) || (id > 9999999))
        return 0;

    return ((id / 10000) * 1000) + 999;
}
