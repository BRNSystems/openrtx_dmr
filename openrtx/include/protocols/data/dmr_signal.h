/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_SIGNAL_H
#define DMR_SIGNAL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DMR signalling sent in one control signalling block (CSBK): call alert,
 * radio check and emergency alarm, docs/specs/dmr-extras.md. A CSBK is the
 * 10 octets of ETSI TS 102 361-1 9.1.1 and the 16-bit CRC of B.3.12.
 */

#define DMR_CSBK_BYTES 12 ///< 10 octets of CSBK and their CRC.

/**
 * What a CSBK says.
 */
enum dmrSignalKind {
    DMR_SIGNAL_NONE = 0,        ///< Not a CSBK of this module.
    DMR_SIGNAL_CALL_ALERT,      ///< Pages the radio addressed.
    DMR_SIGNAL_CALL_ALERT_ACK,  ///< The paged radio is there.
    DMR_SIGNAL_RADIO_CHECK,     ///< Is the radio addressed on and in range?
    DMR_SIGNAL_RADIO_CHECK_ACK, ///< Yes it is.
    DMR_SIGNAL_EMERGENCY_ALARM, ///< The source radio is in emergency.
};

/**
 * A decoded or to be encoded signalling CSBK.
 */
struct dmrSignal {
    uint32_t src; ///< Radio that sent it: the pager, checker or alarm.
    uint32_t dst; ///< Radio or talkgroup addressed.
    uint8_t kind; ///< enum dmrSignalKind.
    uint8_t fid;  ///< Feature set ID of the CSBK.
    bool group;   ///< Emergency alarm: dst is a talkgroup.
};

/**
 * Build a CSBK, CRC included.
 *
 * @param sig: what to send, kind not DMR_SIGNAL_NONE.
 * @param csbk: destination, DMR_CSBK_BYTES long.
 * @return 0, or -EINVAL for a kind that is not sent.
 */
int dmrSignal_encode(const struct dmrSignal *sig, uint8_t *csbk);

/**
 * Read a received CSBK.
 *
 * @param csbk: DMR_CSBK_BYTES received bytes.
 * @param sig: filled when the result is true.
 * @return true for a CSBK of this module with a good CRC. Any other CSBK
 * (repeater wake-up, other services) and a bad CRC give false.
 */
bool dmrSignal_decode(const uint8_t *csbk, struct dmrSignal *sig);

#define DMR_PREAMBLE_MAX 32 ///< Most preamble CSBKs before a data packet.

/**
 * Preamble CSBKs of a choice of the setting dmr_preamble.
 *
 * @param choice: settings_t.dmrPreamble.
 * @return how many are sent, 0 for none, DMR_PREAMBLE_MAX at most.
 */
uint8_t dmrSignal_preambles(const uint8_t choice);

/**
 * Build the preamble of a data packet, ETSI TS 102 361-2 7.1.2.5: CSBKs which
 * tell a receiver that wakes up now and then to stay for the data. Each one
 * counts the bursts still to come.
 *
 * @param header: data header of the packet, DMR_CSBK_BYTES long.
 * @param blocks: data blocks after the header.
 * @param count: CSBKs to build.
 * @param csbk: destination, count * DMR_CSBK_BYTES long.
 */
void dmrSignal_preamble(const uint8_t *header, const uint8_t blocks,
                        const uint8_t count, uint8_t *csbk);

/**
 * CRC of a CSBK, ETSI TS 102 361-1 B.3.12: CRC-CCITT of the 10 octets,
 * inverted and masked with 0xA5A5.
 *
 * @param csbk: the first 10 octets.
 * @return the CRC, sent most significant octet first.
 */
uint16_t dmrSignal_crc(const uint8_t *csbk);

#ifdef __cplusplus
}
#endif

#endif // DMR_SIGNAL_H
