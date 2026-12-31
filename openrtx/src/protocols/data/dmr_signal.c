/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Opcodes and layouts of the signalling CSBKs, docs/specs/dmr-extras.md 3.
 * The CSBK frame is ETSI TS 102 361-1 9.1.1 and its CRC B.3.12. The opcodes
 * and the use of the octets after the FID are not read from the ETSI
 * documents, which are not in the tree: they are the values of
 * RadioFoundry docs/spec/dmr-data.md section 4 at 4f755642, taken as a value
 * list. Verify on radio.
 */

#include "protocols/data/dmr_signal.h"
#include "core/crc.h"
#include "core/utils.h"
#include <errno.h>
#include <string.h>

#define CSBK_CRC_MASK 0xA5A5 ///< ETSI TS 102 361-1 B.3.12.
#define CSBK_CRC_OCTETS 10
#define CSBK_LAST_BLOCK 0x80 ///< Octet 0 bit 7, then the 6-bit opcode.
#define CSBK_OPCODE_MASK 0x3F

/* Octet 2 of the emergency alarm: the target is a radio, not a talkgroup */
#define ALARM_TARGET_RADIO 0x80

/* Octet 2 of the preamble: data follows, not a CSBK; for a talkgroup */
#define PREAMBLE_DATA 0x80
#define PREAMBLE_GROUP 0x40

/* Data header, ETSI TS 102 361-1 9.2.1: the group bit of octet 0, the IDs */
#define HEADER_GROUP 0x80
#define HEADER_IDS 2

/* Octet 3 of the radio check: bit 7 tells the answer from the request */
#define CHECK_ANSWER 0x80

enum csbkOpcode {
    CSBKO_CALL_ALERT = 0x1F,
    CSBKO_CALL_ALERT_ACK = 0x20,
    CSBKO_RADIO_CHECK = 0x24,
    CSBKO_EMERGENCY_ALARM = 0x27,
    CSBKO_PREAMBLE = 0x3D,
};

/* FID of the radio check form of a commercial portable, the one sent */
#define FID_RADIO_CHECK 0x10
#define FID_ETSI 0x00
#define FID_MOTOROLA 0x10

static void put24(uint8_t *dst, const uint32_t value)
{
    dst[0] = (value >> 16) & 0xFF;
    dst[1] = (value >> 8) & 0xFF;
    dst[2] = value & 0xFF;
}

static uint32_t get24(const uint8_t *src)
{
    return ((uint32_t)src[0] << 16) | ((uint32_t)src[1] << 8) | src[2];
}

uint16_t dmrSignal_crc(const uint8_t *csbk)
{
    return ~crc_ccitt(csbk, CSBK_CRC_OCTETS) ^ CSBK_CRC_MASK;
}

static void putCrc(uint8_t *csbk)
{
    const uint16_t crc = dmrSignal_crc(csbk);

    csbk[10] = crc >> 8;
    csbk[11] = crc & 0xFF;
}

int dmrSignal_encode(const struct dmrSignal *sig, uint8_t *csbk)
{
    uint8_t opcode;
    uint8_t fid = sig->fid;
    uint32_t first = sig->dst;
    uint32_t second = sig->src;

    memset(csbk, 0x00, DMR_CSBK_BYTES);

    switch (sig->kind) {
        case DMR_SIGNAL_CALL_ALERT:
            opcode = CSBKO_CALL_ALERT;
            break;
        case DMR_SIGNAL_CALL_ALERT_ACK:
            // Addressed to the pager, from the paged radio
            opcode = CSBKO_CALL_ALERT_ACK;
            break;
        case DMR_SIGNAL_RADIO_CHECK:
        case DMR_SIGNAL_RADIO_CHECK_ACK:
            /*
             * The form of a commercial portable: the checker in the first
             * ID, the checked radio in the second, in the request and in
             * the answer.
             */
            opcode = CSBKO_RADIO_CHECK;
            fid = FID_RADIO_CHECK;
            first = sig->src;
            second = sig->dst;
            if (sig->kind == DMR_SIGNAL_RADIO_CHECK_ACK)
                csbk[3] = CHECK_ANSWER;
            break;
        case DMR_SIGNAL_EMERGENCY_ALARM:
            opcode = CSBKO_EMERGENCY_ALARM;
            if (sig->group == false)
                csbk[2] = ALARM_TARGET_RADIO;
            break;
        default:
            return -EINVAL;
    }

    csbk[0] = CSBK_LAST_BLOCK | opcode;
    csbk[1] = fid;
    put24(csbk + 4, first);
    put24(csbk + 7, second);

    putCrc(csbk);
    return 0;
}

uint8_t dmrSignal_preambles(const uint8_t choice)
{
    static const uint8_t counts[] = { 0,  2,  4,  8,
                                      12, 16, 24, DMR_PREAMBLE_MAX };

    return counts[choice % ARRAY_SIZE(counts)];
}

void dmrSignal_preamble(const uint8_t *header, const uint8_t blocks,
                        const uint8_t count, uint8_t *csbk)
{
    for (uint8_t i = 0; i < count; i++) {
        csbk[0] = CSBK_LAST_BLOCK | CSBKO_PREAMBLE;
        csbk[1] = FID_ETSI;
        csbk[2] = PREAMBLE_DATA;
        if (header[0] & HEADER_GROUP)
            csbk[2] |= PREAMBLE_GROUP;
        // The other preambles, the header and the blocks follow
        csbk[3] = (count - i - 1) + 1 + blocks;
        memcpy(csbk + 4, header + HEADER_IDS, 6);
        putCrc(csbk);
        csbk += DMR_CSBK_BYTES;
    }
}

bool dmrSignal_decode(const uint8_t *csbk, struct dmrSignal *sig)
{
    const uint16_t crc = (csbk[10] << 8) | csbk[11];

    memset(sig, 0x00, sizeof(*sig));

    if ((csbk[0] & CSBK_LAST_BLOCK) == 0)
        return false;
    if (crc != dmrSignal_crc(csbk))
        return false;

    sig->fid = csbk[1];
    if ((sig->fid != FID_ETSI) && (sig->fid != FID_MOTOROLA))
        return false;

    sig->dst = get24(csbk + 4);
    sig->src = get24(csbk + 7);

    switch (csbk[0] & CSBK_OPCODE_MASK) {
        case CSBKO_CALL_ALERT:
            sig->kind = DMR_SIGNAL_CALL_ALERT;
            return true;
        case CSBKO_CALL_ALERT_ACK:
            sig->kind = DMR_SIGNAL_CALL_ALERT_ACK;
            return true;
        case CSBKO_RADIO_CHECK:
            /*
             * Only the form sent: FID 0x10, the checker first. Any other bit
             * of octet 3 is another service on the opcode.
             */
            if ((sig->fid != FID_RADIO_CHECK)
                || ((csbk[3] & ~CHECK_ANSWER) != 0))
                return false;
            sig->kind = (csbk[3] & CHECK_ANSWER) ? DMR_SIGNAL_RADIO_CHECK_ACK :
                                                   DMR_SIGNAL_RADIO_CHECK;
            sig->src = sig->dst;
            sig->dst = get24(csbk + 7);
            return true;
        case CSBKO_EMERGENCY_ALARM:
            sig->kind = DMR_SIGNAL_EMERGENCY_ALARM;
            sig->group = (csbk[2] & ALARM_TARGET_RADIO) == 0;
            return true;
        default:
            return false;
    }
}
