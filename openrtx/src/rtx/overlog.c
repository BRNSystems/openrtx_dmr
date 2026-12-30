/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/overlog.h"
#include <string.h>

#define POWER_UNIT_MW 50 ///< TX power unit of a record.
#define DURATION_MS 100  ///< Length unit of a record.
#define DURATION_MAX 0xFFFFU

enum overState {
    OVER_IDLE = 0,
    OVER_TX,
    OVER_RX,
};

void overlog_reset(struct overLog *ol, const uint32_t smsGeneration)
{
    memset(ol, 0, sizeof(*ol));
    ol->smsGeneration = smsGeneration;
}

/*
 * Copy a name of up to n bytes into a record field, without trailing
 * spaces, NUL padded. An empty name leaves the field as it is, so that a
 * caller once known stays known.
 */
static void setParty(char *field, const char *name, size_t n)
{
    if (n > EVENTLOG_PARTY_LEN)
        n = EVENTLOG_PARTY_LEN;

    size_t len = strnlen(name, n);
    while ((len > 0) && (name[len - 1] == ' '))
        len--;

    if (len == 0)
        return;

    memset(field, 0, EVENTLOG_PARTY_LEN);
    memcpy(field, name, len);
}

/*
 * A DMR ID or POCSAG RIC, in decimal, as a record field; 0 is not set.
 */
static void setPartyId(char *field, uint32_t id)
{
    char digits[EVENTLOG_PARTY_LEN];
    size_t n = 0;

    if (id == 0)
        return;

    while ((id > 0) && (n < sizeof(digits))) {
        digits[sizeof(digits) - 1 - n] = (char)('0' + (id % 10));
        id /= 10;
        n++;
    }

    setParty(field, digits + sizeof(digits) - n, n);
}

static uint16_t duration(const long long ms)
{
    const long long units = ms / DURATION_MS;

    return (units > DURATION_MAX) ? DURATION_MAX : (uint16_t)units;
}

static void begin(struct overLog *ol, const uint8_t state,
                  const rtxStatus_t *status, const long long now,
                  const datetime_t *time)
{
    memset(&ol->rec, 0, sizeof(ol->rec));
    ol->rec.time = eventlog_packTime(time);
    ol->rec.mode = status->opMode;
    ol->start = now;
    ol->heard = now;
    ol->state = state;
}

static void beginTx(struct overLog *ol, const rtxStatus_t *status,
                    const long long now, const datetime_t *time)
{
    uint32_t power = (status->txPower + (POWER_UNIT_MW / 2)) / POWER_UNIT_MW;

    begin(ol, OVER_TX, status, now, time);
    ol->rec.kind = EVENT_TX;
    ol->rec.frequency = status->txFrequency;
    ol->rec.info = (power > UINT8_MAX) ? UINT8_MAX : (uint8_t)power;

    if (status->opMode == OPMODE_M17) {
        setParty(ol->rec.src, status->source_address,
                 sizeof(status->source_address));
        setParty(ol->rec.dst, status->destination_address,
                 sizeof(status->destination_address));
    }
#ifdef CONFIG_DMR
    if (rtx_isDmrMode(status->opMode)) {
        setPartyId(ol->rec.src, status->dmrOwnId);
        setPartyId(ol->rec.dst, status->dmrDstId);
    }
#endif
}

/*
 * The caller and the destination, while the OpMode has them.
 */
static void followRx(struct overLog *ol, const rtxStatus_t *status,
                     const rssi_t rssi)
{
    if (rssi > ol->rec.level)
        ol->rec.level = (rssi > INT8_MAX) ? INT8_MAX : (int8_t)rssi;

    if ((status->opMode == OPMODE_M17) && status->lsfOk) {
        setParty(ol->rec.src, status->M17_src, sizeof(status->M17_src));
        setParty(ol->rec.dst, status->M17_dst, sizeof(status->M17_dst));
    }
#ifdef CONFIG_DMR
    if (rtx_isDmrMode(status->opMode) && status->dmrRxActive) {
        setPartyId(ol->rec.src, status->dmrRxSrc);
        setPartyId(ol->rec.dst, status->dmrRxDst);
        ol->rec.info = status->dmrRxCc
                     | (status->dmrRxPrivate ? EVENTLOG_INFO_PRIVATE : 0);
    }
#endif
#ifdef CONFIG_YSF
    if ((status->opMode == OPMODE_YSF) && status->ysfRxActive) {
        setParty(ol->rec.src, status->ysfRxSrc, sizeof(status->ysfRxSrc));
        setParty(ol->rec.dst, status->ysfRxDst, sizeof(status->ysfRxDst));
    }
#endif
}

/*
 * End the over: true if it was long enough to be recorded.
 */
static bool finish(struct overLog *ol, const long long end,
                   struct eventRecord *done)
{
    const long long length = end - ol->start;

    ol->state = OVER_IDLE;
    if (length < OVERLOG_MIN_MS)
        return false;

    ol->rec.duration = duration(length);
    *done = ol->rec;
    return true;
}

static bool message(struct overLog *ol, const rtxStatus_t *status,
                    const datetime_t *time, struct eventRecord *done)
{
    ol->smsGeneration = status->smsRxGeneration;

    memset(done, 0, sizeof(*done));
    done->time = eventlog_packTime(time);
    done->kind = EVENT_MESSAGE;
    done->mode = status->opMode;
    done->frequency = status->rxFrequency;
    done->info = status->smsRxTransport;

    setParty(done->src, status->smsRxSourceCall,
             sizeof(status->smsRxSourceCall));
    if (done->src[0] == '\0')
        setPartyId(done->src, status->smsRxSource);
    setParty(done->dst, status->smsRxDestinationCall,
             sizeof(status->smsRxDestinationCall));
    if (done->dst[0] == '\0')
        setPartyId(done->dst, status->smsRxDestination);

    return true;
}

bool overlog_update(struct overLog *ol, const rtxStatus_t *status,
                    const rssi_t rssi, const long long now,
                    const datetime_t *time, struct eventRecord *done)
{
    const bool tx = (status->opStatus == TX);
    const bool heard = (status->opStatus == RX) && status->rxActivity;

    switch (ol->state) {
        case OVER_TX:
            if (!tx)
                return finish(ol, now, done);
            return false;

        case OVER_RX: {
            const bool retuned = (status->rxFrequency != ol->rec.frequency)
                              || (status->opMode != ol->rec.mode);

            if (tx || (heard && retuned))
                return finish(ol, ol->heard, done);

#ifdef CONFIG_SELCALL
            // An ID sent at PTT release is known only after the signal
            if (status->opMode == OPMODE_FM)
                setParty(ol->rec.src, status->selcallRxId,
                         sizeof(status->selcallRxId));
#endif
            if (heard) {
                ol->heard = now;
                followRx(ol, status, rssi);
            } else if ((now - ol->heard) > OVERLOG_HOLD_MS) {
                return finish(ol, ol->heard, done);
            }
            break;
        }

        default:
            if (tx) {
                beginTx(ol, status, now, time);
            } else if (heard) {
                begin(ol, OVER_RX, status, now, time);
                ol->rec.kind = EVENT_RX;
                ol->rec.frequency = status->rxFrequency;
                ol->rec.level = INT8_MIN;
                followRx(ol, status, rssi);
            }
            break;
    }

    if (status->smsRxGeneration != ol->smsGeneration)
        return message(ol, status, time, done);

    return false;
}
