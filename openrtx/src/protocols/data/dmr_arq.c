/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Behaviour and times: docs/specs/ip-over-dmr.md, after ETSI TS 102 361-3
 * 5.4 and TS 102 361-1 8.2.2.
 */

#include "protocols/data/dmr_arq.h"
#include <errno.h>
#include <string.h>

/*
 * Sequence number entry of a radio. A new one starts from the clock: a
 * radio that still knows our numbers from before a restart would else take
 * the packet for a repeat.
 */
static struct dmrArqPeer *findPeer(struct dmrArq *arq, const uint32_t id,
                                   const long long now)
{
    for (size_t i = 0; i < DMR_ARQ_PEERS; i++) {
        if (arq->peers[i].id == id)
            return &arq->peers[i];
    }

    struct dmrArqPeer *peer = &arq->peers[arq->nextPeer];
    arq->nextPeer = (arq->nextPeer + 1) % DMR_ARQ_PEERS;
    peer->id = id;
    peer->seq = now % DMR_DATA_SEQ_MODULO;
    return peer;
}

static void finish(struct dmrArq *arq, const int result)
{
    arq->state = DMR_ARQ_DONE;
    arq->result = result;
}

/*
 * Send again, or end with a result once the tries are used up.
 */
static void retry(struct dmrArq *arq, const uint64_t received, const int result)
{
    if (arq->triesLeft == 0) {
        finish(arq, result);
        return;
    }

    arq->received = received;
    arq->state = DMR_ARQ_READY;
}

/*
 * The receiver waits for another sequence number: the packet becomes a new
 * one under it.
 */
static void resynchronize(struct dmrArq *arq, const uint8_t expected)
{
    struct dmrArqPeer *peer = findPeer(arq, arq->pkt.dst, 0);

    arq->pkt.seq = expected;
    peer->seq = (expected + 1) % DMR_DATA_SEQ_MODULO;
    arq->firstTry = true;
    retry(arq, 0, -EIO);
}

void dmrArq_reset(struct dmrArq *arq)
{
    memset(arq, 0x00, sizeof(*arq));
}

bool dmrArq_busy(const struct dmrArq *arq)
{
    return arq->state != DMR_ARQ_IDLE;
}

int dmrArq_start(struct dmrArq *arq, const struct dmrDataPacket *pkt,
                 const long long now)
{
    if (dmrArq_busy(arq))
        return -EBUSY;
    if (pkt->group)
        return -EINVAL;

    struct dmrArqPeer *peer = findPeer(arq, pkt->dst, now);

    arq->pkt = *pkt;
    arq->pkt.format = DMR_DATA_CONFIRMED;
    arq->pkt.seq = peer->seq;
    peer->seq = (peer->seq + 1) % DMR_DATA_SEQ_MODULO;
    arq->received = 0;
    arq->triesLeft = DMR_ARQ_TRIES;
    arq->firstTry = true;
    arq->state = DMR_ARQ_READY;
    return 0;
}

int dmrArq_build(struct dmrArq *arq, uint8_t *bursts)
{
    if (arq->state != DMR_ARQ_READY)
        return 0;

    int blocks = arq->firstTry ?
                     dmrData_encode(&arq->pkt, bursts) :
                     dmrData_encodeRetry(&arq->pkt, arq->received, bursts);
    if (blocks < 0) {
        finish(arq, blocks);
        return blocks;
    }

    dmrData_terminator(&arq->pkt,
                       bursts + DMR_DATA_BLOCK_BYTES
                           + (blocks * dmr_blockBytes(arq->pkt.rate)));
    arq->firstTry = false;
    arq->triesLeft--;
    arq->state = DMR_ARQ_SENDING;
    return blocks;
}

void dmrArq_sent(struct dmrArq *arq, const long long now)
{
    if (arq->state != DMR_ARQ_SENDING)
        return;

    arq->state = DMR_ARQ_WAITING;
    arq->deadline = now + DMR_ARQ_ANSWER_MS;
}

void dmrArq_abort(struct dmrArq *arq, const int result)
{
    if ((arq->state != DMR_ARQ_IDLE) && (arq->state != DMR_ARQ_DONE))
        finish(arq, result);
}

void dmrArq_response(struct dmrArq *arq, const struct dmrDataResponse *rsp)
{
    const struct dmrDataPacket *pkt = &arq->pkt;

    if ((arq->state == DMR_ARQ_IDLE) || (arq->state == DMR_ARQ_DONE)
        || (rsp->src != pkt->dst) || (rsp->dst != pkt->src)
        || (rsp->sap != pkt->sap))
        return;

    // Late, but it says all: the packet arrived
    if ((rsp->kind == DMR_RESPONSE_ACK) && (rsp->status == pkt->seq)) {
        finish(arq, 0);
        return;
    }

    if (arq->state != DMR_ARQ_WAITING)
        return; // Of an earlier try: the one under way has its own answer

    // The only status that is not the number of the packet answered
    if (rsp->kind == DMR_RESPONSE_NACK_SEQUENCE) {
        resynchronize(arq, rsp->status);
        return;
    }

    if (rsp->status != pkt->seq)
        return;

    switch (rsp->kind) {
        case DMR_RESPONSE_SELECTIVE:
            if (rsp->received == UINT64_MAX)
                finish(arq, 0);
            else
                retry(arq, rsp->received, -EIO);
            break;
        case DMR_RESPONSE_NACK_REFUSED:
        case DMR_RESPONSE_NACK_DENIED:
            finish(arq, -EACCES);
            break;
        case DMR_RESPONSE_NACK_FORMAT:
        case DMR_RESPONSE_NACK_CRC:
        case DMR_RESPONSE_NACK_MEMORY:
            retry(arq, 0, -EIO);
            break;
        default:
            break; // Unknown: as no answer
    }
}

bool dmrArq_poll(struct dmrArq *arq, const long long now, int *result)
{
    if ((arq->state == DMR_ARQ_WAITING) && (now >= arq->deadline))
        retry(arq, 0, -ETIMEDOUT);

    if (arq->state != DMR_ARQ_DONE)
        return false;

    *result = arq->result;
    arq->state = DMR_ARQ_IDLE;
    return true;
}
