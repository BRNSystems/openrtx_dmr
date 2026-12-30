/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DMR_ARQ_H
#define DMR_ARQ_H

#include "protocols/data/dmr_data.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Sender of confirmed DMR data: one packet at a time, sent until the other
 * radio answers that it has it (stop and wait, ETSI TS 102 361-3 5.4). The
 * caller transmits the bursts and reports the time, in ms.
 */

#define DMR_ARQ_TRIES 4        ///< Transmissions of a packet, at most.
#define DMR_ARQ_ANSWER_MS 3000 ///< Longest wait for an answer.
#define DMR_ARQ_PEERS 4        ///< Radios whose sequence number is kept.

/**
 * State of the sender.
 */
enum dmrArqState {
    DMR_ARQ_IDLE = 0, ///< No packet.
    DMR_ARQ_READY,    ///< A try waits for the link layer.
    DMR_ARQ_SENDING,  ///< A try is on air.
    DMR_ARQ_WAITING,  ///< Waiting for the answer.
    DMR_ARQ_DONE,     ///< Ended, the result was not taken yet.
};

/**
 * Sequence number of the next packet to a radio.
 */
struct dmrArqPeer {
    uint32_t id; ///< DMR ID, 0 when unused.
    uint8_t seq; ///< Send sequence number.
};

struct dmrArq {
    long long deadline;       ///< End of the wait for the answer.
    uint64_t received;        ///< Bit N: the other radio has block N.
    struct dmrArqPeer peers[DMR_ARQ_PEERS];
    int result;               ///< Of the packet that ended.
    struct dmrDataPacket pkt; ///< Packet being sent.
    uint8_t state;            ///< enum dmrArqState.
    uint8_t triesLeft;        ///< Transmissions left.
    uint8_t nextPeer;         ///< Entry of peers replaced next.
    bool firstTry;            ///< Nothing was sent under this number yet.
};

/**
 * Forget the packet and the sequence numbers.
 *
 * @param arq: sender.
 */
void dmrArq_reset(struct dmrArq *arq);

/**
 * @param arq: sender.
 * @return true while a packet is on its way, or its result was not taken.
 */
bool dmrArq_busy(const struct dmrArq *arq);

/**
 * Start sending a packet.
 *
 * @param arq: sender.
 * @param pkt: packet, copied. Its format and sequence number are set here.
 * @param now: current time, it gives the first number to an unknown radio.
 * @return 0 on success, -EBUSY while another one is on its way, -EINVAL for
 * a talkgroup, which cannot answer.
 */
int dmrArq_start(struct dmrArq *arq, const struct dmrDataPacket *pkt,
                 const long long now);

/**
 * Build the next transmission.
 *
 * @param arq: sender.
 * @param bursts: destination, DMR_DATA_TX_BYTES long: the data header, the
 * blocks and a terminator.
 * @return the number of data blocks, 0 if there is nothing to transmit now,
 * or a negative errno value if the packet cannot be sent, which ends it.
 */
int dmrArq_build(struct dmrArq *arq, uint8_t *bursts);

/**
 * Report the end of the transmission built last.
 *
 * @param arq: sender.
 * @param now: current time.
 */
void dmrArq_sent(struct dmrArq *arq, const long long now);

/**
 * Give up the packet.
 *
 * @param arq: sender.
 * @param result: negative errno value for its result.
 */
void dmrArq_abort(struct dmrArq *arq, const int result);

/**
 * Take a received response into account; others' are ignored.
 *
 * @param arq: sender.
 * @param rsp: received response.
 */
void dmrArq_response(struct dmrArq *arq, const struct dmrDataResponse *rsp);

/**
 * Check for a missing answer, and for the end of the packet.
 *
 * @param arq: sender.
 * @param now: current time.
 * @param result: filled at the end of the packet with 0 if the other radio
 * has it, -ETIMEDOUT if it did not answer, -EIO if it never got it right,
 * -EACCES if it was refused, or the value given to dmrArq_abort().
 * @return true once for each packet, when it ends.
 */
bool dmrArq_poll(struct dmrArq *arq, const long long now, int *result);

#ifdef __cplusplus
}
#endif

#endif // DMR_ARQ_H
