/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MDC1200_H
#define MDC1200_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * MDC1200 packets, the caller ID of analog Motorola radios
 * (docs/specs/msk-id.md). The bits here are those before the modulation,
 * which are the running XORs of the bits of 1800 Hz.
 */

#define MDC1200_SYNC 0x07092A446FULL ///< Sync word, sent highest bit first.
#define MDC1200_SYNC_BITS 40
#define MDC1200_BITS 112             ///< Bits after the sync word.
#define MDC1200_BYTES (MDC1200_BITS / 8)

/**
 * Operations with the ID of the sender.
 */
enum mdc1200Op {
    MDC1200_OP_EMERGENCY = 0x00, ///< Emergency, argument 0x80.
    MDC1200_OP_PTT_ID = 0x01,    ///< Argument 0x80 at press, 0 at release.
};

/**
 * A packet.
 */
struct mdc1200Packet {
    uint16_t unit; ///< Unit ID, shown in hexadecimal.
    uint8_t op;    ///< Operation, enum mdc1200Op or another.
    uint8_t arg;   ///< Argument of the operation.
};

/**
 * Make the bits after the sync word.
 *
 * @param packet: the packet.
 * @param bits: filled with the bits, the first one in the highest bit.
 */
void mdc1200_encode(const struct mdc1200Packet *packet,
                    uint8_t bits[MDC1200_BYTES]);

/**
 * Read the bits after the sync word, correcting errors.
 *
 * @param bits: the bits, the first one in the highest bit.
 * @param packet: filled with the packet.
 * @return true if the checksum is right; else packet is unchanged.
 */
bool mdc1200_decode(const uint8_t bits[MDC1200_BYTES],
                    struct mdc1200Packet *packet);

#ifdef __cplusplus
}
#endif

#endif // MDC1200_H
