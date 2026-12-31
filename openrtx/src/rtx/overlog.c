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

/// DMR: bits of the info byte with the average, 0 none, 1 + steps below.
#define AVERAGE_SHIFT 4
#define AVERAGE_MASK 0x70
#define AVERAGE_STEP_DB 2
#define AVERAGE_STEPS 6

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
    ol->levels = 0;
    ol->levelSum = 0;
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

    if ((status->opMode == OPMODE_M17) || (status->opMode == OPMODE_DSTAR)) {
        setParty(ol->rec.src, status->source_address,
                 sizeof(status->source_address));
        setParty(ol->rec.dst, status->destination_address,
                 sizeof(status->destination_address));
    }
#ifdef CONFIG_DMR
    if (rtx_isDmrMode(status->opMode)) {
        setPartyId(ol->rec.src, status->dmrOwnId);
        setPartyId(ol->rec.dst, status->dmrCallId);
    }
#endif
#ifdef CONFIG_NXDN
    if (status->opMode == OPMODE_NXDN) {
        setPartyId(ol->rec.src, status->nxdnOwnId);
        setPartyId(ol->rec.dst, status->nxdnDstId);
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
    ol->levelSum += rssi;
    ol->levels++;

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
#ifdef CONFIG_NXDN
    if ((status->opMode == OPMODE_NXDN) && status->nxdnRxActive) {
        setPartyId(ol->rec.src, status->nxdnRxSrc);
        setPartyId(ol->rec.dst, status->nxdnRxDst);
    }
#endif
#ifdef CONFIG_DSTAR
    if ((status->opMode == OPMODE_DSTAR) && status->dstarRxActive) {
        setParty(ol->rec.src, status->dstarRxMy, sizeof(status->dstarRxMy));
        setParty(ol->rec.dst, status->dstarRxUr, sizeof(status->dstarRxUr));
    }
#endif
#ifdef CONFIG_P25
    if ((status->opMode == OPMODE_P25) && (status->p25RxSrc != 0)) {
        setPartyId(ol->rec.src, status->p25RxSrc);
        setPartyId(ol->rec.dst, status->p25RxDst);
    }
#endif
}

static bool isDmr(const struct eventRecord *rec)
{
    return (rec->mode == OPMODE_DMR) || (rec->mode == OPMODE_DMR2);
}

/*
 * Put the average level into a record: in DMR as steps below the strongest,
 * beside the colour code, else in dBm.
 */
static void setAverage(struct eventRecord *rec, const int8_t dbm)
{
    if (isDmr(rec) == false) {
        rec->info = (uint8_t)dbm;
        return;
    }

    int below = (rec->level - dbm + (AVERAGE_STEP_DB / 2)) / AVERAGE_STEP_DB;
    if (below > AVERAGE_STEPS)
        below = AVERAGE_STEPS;

    rec->info = (rec->info & ~AVERAGE_MASK) | ((below + 1) << AVERAGE_SHIFT);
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
    if (ol->levels != 0) {
        const int32_t average = ol->levelSum / (int32_t)ol->levels;
        setAverage(&ol->rec, (average < INT8_MIN) ? INT8_MIN : (int8_t)average);
    }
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

#ifdef CONFIG_SELCALL
/*
 * The end of a long ID tells callers apart: an ATIS number is a 9 and the
 * number of the ship.
 */
static void setFmCaller(char *dst, const char *id)
{
    const size_t length = strlen(id);
    const size_t skip = (length > EVENTLOG_PARTY_LEN) ?
                            (length - EVENTLOG_PARTY_LEN) :
                            0U;

    setParty(dst, id + skip, length - skip);
}
#endif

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
                setFmCaller(ol->rec.src, status->fmRxId);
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

int8_t overlog_average(const struct eventRecord *rec)
{
    if (rec->kind != EVENT_RX)
        return 0;
    if (isDmr(rec) == false)
        return (int8_t)rec->info;

    const uint8_t steps = (rec->info & AVERAGE_MASK) >> AVERAGE_SHIFT;

    return (steps == 0) ? 0 : rec->level - ((steps - 1) * AVERAGE_STEP_DB);
}
