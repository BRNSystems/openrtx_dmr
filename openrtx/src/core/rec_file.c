/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/ima_adpcm.h"
#include "core/rec_file.h"
#include "rtx/rtx.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

static const uint8_t magic[] = { 'O', 'R', 'V', 'R' };

#define WAV_RATE 8000     ///< Samples per second.
#define CHUNK_HEAD 8      ///< Bytes of a chunk id and size.
#define RIFF_HEAD 12      ///< "RIFF", size, "WAVE".
#define FMT_PCM_BYTES 16  ///< fmt chunk of PCM.
#define FMT_ULAW_BYTES 18 ///< fmt chunk of mu-law, with cbSize.
#define FMT_IMA_BYTES 20  ///< fmt chunk of IMA ADPCM, samples a block.
#define FACT_BYTES 4      ///< fact chunk: the sample count.
#define WAVE_PCM 1        ///< fmt format tag, PCM.
#define WAVE_ULAW 7       ///< fmt format tag, mu-law.
#define WAVE_ADPCM 0x11   ///< fmt format tag, IMA ADPCM.
#define ADPCM_BITS 4      ///< Bits of an IMA ADPCM sample.
#define ADPCM_EXTRA 2     ///< cbSize of IMA ADPCM: samples a block.
#define ULAW_BIAS 0x84    ///< G.711 bias.
#define ULAW_CLIP 32635   ///< Largest magnitude before the bias.

// Field offsets of a version 1 header, docs/specs/voice-recorder.md
enum recHeaderOffset {
    OFS_MAGIC = 0,
    OFS_VERSION = 4,
    OFS_HEADER_SIZE = 5,
    OFS_FORMAT = 6,
    OFS_FRAME_SIZE = 7,
    OFS_FRAME_MS = 8,
    OFS_MODE = 9,
    OFS_FLAGS = 10,
    OFS_START = 12,
    OFS_FREQUENCY = 20,
    OFS_SRC_ID = 24,
    OFS_DST_ID = 28,
    OFS_CALLSIGN = 32,
};

static void putU32(uint8_t *p, const uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t getU32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void putU16(uint8_t *p, const uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static uint16_t getU16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

bool recFile_isWav(const uint8_t format)
{
    return (format == REC_FORMAT_PCM) || (format == REC_FORMAT_ULAW)
        || (format == REC_FORMAT_ADPCM);
}

size_t recFile_frameSize(const uint8_t format)
{
    switch (format) {
        case REC_FORMAT_CODEC2:
            return 8;
        case REC_FORMAT_AMBE:
            return 9;
        case REC_FORMAT_PCM:
            return 2 * REC_FRAME_SAMPLES;
        case REC_FORMAT_ULAW:
            return REC_FRAME_SAMPLES;
        case REC_FORMAT_ADPCM:
            return IMA_ADPCM_BLOCK_BYTES;
        default:
            return 0;
    }
}

static void writeOwnHeader(const struct recHeader *hdr, uint8_t *buf)
{
    const size_t frame = recFile_frameSize(hdr->format);

    memset(buf, 0, REC_HEADER_SIZE);
    memcpy(buf + OFS_MAGIC, magic, sizeof(magic));
    buf[OFS_VERSION] = REC_FILE_VERSION;
    buf[OFS_HEADER_SIZE] = REC_HEADER_SIZE;
    buf[OFS_FORMAT] = hdr->format;
    buf[OFS_FRAME_SIZE] = (frame <= UINT8_MAX) ? (uint8_t)frame : 0;
    buf[OFS_FRAME_MS] = REC_FRAME_MS;
    buf[OFS_MODE] = hdr->mode;
    buf[OFS_FLAGS] = hdr->flags;

    uint8_t *t = buf + OFS_START;
    t[0] = hdr->start.year;
    t[1] = hdr->start.month;
    t[2] = hdr->start.day;
    t[3] = hdr->start.hour;
    t[4] = hdr->start.minute;
    t[5] = hdr->start.second;

    putU32(buf + OFS_FREQUENCY, hdr->frequency);
    putU32(buf + OFS_SRC_ID, hdr->srcId);
    putU32(buf + OFS_DST_ID, hdr->dstId);
    memcpy(buf + OFS_CALLSIGN, hdr->callsign, REC_CALLSIGN_SIZE);
}

static size_t fmtBytes(const uint8_t format)
{
    switch (format) {
        case REC_FORMAT_ULAW:
            return FMT_ULAW_BYTES;
        case REC_FORMAT_ADPCM:
            return FMT_IMA_BYTES;
        default:
            return FMT_PCM_BYTES;
    }
}

/*
 * A compressed format carries a fact chunk, the number of samples, after
 * the fmt chunk.
 */
static size_t factBytes(const uint8_t format)
{
    return (format == REC_FORMAT_ADPCM) ? (CHUNK_HEAD + FACT_BYTES) : 0;
}

/*
 * fmt chunk body: tag, channels, rate, byte rate, block align, bits, and
 * for formats other than PCM the size of the extra fields that follow.
 */
static void putFmt(uint8_t *p, const uint8_t format, const uint32_t rate)
{
    uint16_t tag = WAVE_PCM;
    uint16_t align = 2;
    uint16_t bits = 16;
    uint32_t byteRate = rate * 2U;

    if (format == REC_FORMAT_ULAW) {
        tag = WAVE_ULAW;
        align = 1;
        bits = 8;
        byteRate = rate;
    } else if (format == REC_FORMAT_ADPCM) {
        tag = WAVE_ADPCM;
        align = IMA_ADPCM_BLOCK_BYTES;
        bits = ADPCM_BITS;
        byteRate = (rate * IMA_ADPCM_BLOCK_BYTES) / IMA_ADPCM_BLOCK_SAMPLES;
    }

    putU16(p, tag);
    putU16(p + 2, 1);
    putU32(p + 4, rate);
    putU32(p + 8, byteRate);
    putU16(p + 12, align);
    putU16(p + 14, bits);
    if (format == REC_FORMAT_ADPCM) {
        putU16(p + 16, ADPCM_EXTRA);
        putU16(p + 18, IMA_ADPCM_BLOCK_SAMPLES);
    }
}

static uint8_t *putChunk(uint8_t *p, const char *id, const uint32_t size)
{
    memcpy(p, id, 4);
    putU32(p + 4, size);
    return p + CHUNK_HEAD;
}

void recFile_wavSizes(const struct recHeader *hdr, uint8_t *riff, uint8_t *data)
{
    putU32(riff, (uint32_t)(hdr->headerSize - CHUNK_HEAD) + hdr->dataBytes);
    putU32(data, hdr->dataBytes);
}

bool recFile_wavFact(const struct recHeader *hdr, uint8_t *fact)
{
    if (factBytes(hdr->format) == 0)
        return false;

    putU32(fact, hdr->samples);
    return true;
}

uint32_t recFile_adpcmSamples(const struct recHeader *hdr)
{
    if (hdr->hasSamples)
        return hdr->samples;

    const uint64_t samples = (uint64_t)(hdr->dataBytes /
        IMA_ADPCM_BLOCK_BYTES) * IMA_ADPCM_BLOCK_SAMPLES;
    return (samples > UINT32_MAX) ? UINT32_MAX : (uint32_t)samples;
}

size_t recFile_writeHeader(const struct recHeader *hdr, uint8_t *buf)
{
    if (!recFile_isWav(hdr->format)) {
        writeOwnHeader(hdr, buf);
        return REC_HEADER_SIZE;
    }

    const uint32_t rate = (hdr->rate != 0) ? hdr->rate : WAV_RATE;
    const size_t fmt = fmtBytes(hdr->format);
    const size_t fact = factBytes(hdr->format);
    const size_t size = RIFF_HEAD + CHUNK_HEAD + fmt + fact + CHUNK_HEAD
                      + REC_HEADER_SIZE + CHUNK_HEAD;
    uint8_t *p = buf;

    memset(buf, 0, size);
    p = putChunk(p, "RIFF", (uint32_t)(size - CHUNK_HEAD) + hdr->dataBytes);
    memcpy(p, "WAVE", 4);
    p += 4;

    p = putChunk(p, "fmt ", (uint32_t)fmt);
    putFmt(p, hdr->format, rate);
    p += fmt;

    if (fact != 0) {
        p = putChunk(p, "fact", FACT_BYTES);
        recFile_wavFact(hdr, p);
        p += FACT_BYTES;
    }

    p = putChunk(p, "orvr", REC_HEADER_SIZE);
    writeOwnHeader(hdr, p);
    p += REC_HEADER_SIZE;

    putChunk(p, "data", hdr->dataBytes);

    return size;
}

/*
 * IMA ADPCM plays in the block size the recorder writes only.
 */
static int parseAdpcmFmt(const uint8_t *p, const uint32_t size)
{
    if ((size < FMT_IMA_BYTES) || (getU16(p + 16) < ADPCM_EXTRA))
        return -EINVAL;
    if (getU16(p + 14) != ADPCM_BITS)
        return -EINVAL;
    if (getU16(p + 12) != IMA_ADPCM_BLOCK_BYTES)
        return -EPROTONOSUPPORT;
    if (getU16(p + 18) != IMA_ADPCM_BLOCK_SAMPLES)
        return -EPROTONOSUPPORT;

    return 0;
}

/*
 * The fmt chunk: 8 or 16 kHz mono, 16-bit PCM, 8-bit mu-law or 4-bit IMA
 * ADPCM; any other rate is refused, so the recorder never plays a file at
 * the wrong speed.
 */
static int parseFmt(const uint8_t *p, const uint32_t size, uint8_t *format,
                    uint16_t *rate)
{
    if (size < FMT_PCM_BYTES)
        return -EINVAL;

    const uint16_t tag = getU16(p);
    const uint16_t bits = getU16(p + 14);
    const uint32_t hz = getU32(p + 4);
    if (getU16(p + 2) != 1)
        return -EINVAL;
    if ((hz != WAV_RATE) && (hz != REC_RATE_16K))
        return -EPROTONOSUPPORT;
    *rate = (uint16_t)hz;

    if ((tag == WAVE_PCM) && (bits == 16))
        *format = REC_FORMAT_PCM;
    else if ((tag == WAVE_ULAW) && (bits == 8))
        *format = REC_FORMAT_ULAW;
    else if (tag == WAVE_ADPCM)
        *format = REC_FORMAT_ADPCM;
    else
        return -EINVAL;

    if (*format == REC_FORMAT_ADPCM)
        return parseAdpcmFmt(p, size);

    return 0;
}

static int parseOwn(const uint8_t *buf, const size_t len,
                    struct recHeader *hdr);

static int parseWav(const uint8_t *buf, const size_t len, struct recHeader *hdr)
{
    uint8_t format = REC_FORMAT_NONE;
    uint16_t rate = WAV_RATE;
    uint32_t samples = 0;
    bool hasSamples = false;
    size_t pos = RIFF_HEAD;

    memset(hdr, 0, sizeof(*hdr));

    while ((pos + CHUNK_HEAD) <= len) {
        const uint8_t *id = buf + pos;
        const uint32_t size = getU32(buf + pos + 4);
        const size_t body = pos + CHUNK_HEAD;

        if (memcmp(id, "data", 4) == 0) {
            if (format == REC_FORMAT_NONE)
                return -EINVAL;
            hdr->format = format;
            hdr->rate = rate;
            hdr->headerSize = (uint16_t)body;
            hdr->dataBytes = size;
            if (format == REC_FORMAT_ADPCM) {
                const uint64_t capacity = (uint64_t)(size /
                    IMA_ADPCM_BLOCK_BYTES) * IMA_ADPCM_BLOCK_SAMPLES;
                if (hasSamples && (samples > capacity))
                    return -EINVAL;
                hdr->samples = samples;
                hdr->hasSamples = hasSamples;
            }
            return 0;
        }

        // Every other chunk must fit in what was read
        if ((size > len) || ((body + size) > len))
            return -EINVAL;

        if (memcmp(id, "fmt ", 4) == 0) {
            const int ret = parseFmt(buf + body, size, &format, &rate);
            if (ret < 0)
                return ret;
        } else if (memcmp(id, "fact", 4) == 0) {
            if (size < FACT_BYTES)
                return -EINVAL;
            samples = getU32(buf + body);
            hasSamples = true;
        } else if (memcmp(id, "orvr", 4) == 0) {
            hdr->format = format;
            if (parseOwn(buf + body, size, hdr) < 0)
                memset(hdr, 0, sizeof(*hdr));
        }

        // Chunks are padded to an even size
        pos = body + size + (size & 1U);
    }

    return -EINVAL;
}

int recFile_parseHeader(const uint8_t *buf, const size_t len,
                        struct recHeader *hdr)
{
    if ((len >= RIFF_HEAD) && (memcmp(buf, "RIFF", 4) == 0)
        && (memcmp(buf + 8, "WAVE", 4) == 0))
        return parseWav(buf, len, hdr);

    hdr->format = REC_FORMAT_NONE;
    hdr->samples = 0;
    hdr->hasSamples = false;
    const int ret = parseOwn(buf, len, hdr);
    hdr->rate = WAV_RATE;
    return ret;
}

/*
 * The 48-byte header. Inside a WAV file hdr->format holds the format of
 * the fmt chunk, which wins; the offset is set by the caller.
 */
static int parseOwn(const uint8_t *buf, const size_t len, struct recHeader *hdr)
{
    if (len < REC_HEADER_SIZE)
        return -EINVAL;

    if (memcmp(buf + OFS_MAGIC, magic, sizeof(magic)) != 0)
        return -EINVAL;

    // A later version keeps the fields of this one: only the size may grow
    const uint8_t size = buf[OFS_HEADER_SIZE];
    const uint8_t wavFormat = hdr->format;
    const bool inWav = recFile_isWav(wavFormat);
    const size_t frame = recFile_frameSize(buf[OFS_FORMAT]);
    if ((buf[OFS_VERSION] < REC_FILE_VERSION) || (size < REC_HEADER_SIZE)
        || (frame == 0) || (buf[OFS_FRAME_MS] != REC_FRAME_MS)
        || (!inWav && (buf[OFS_FRAME_SIZE] != frame)))
        return -EINVAL;

    const uint8_t *t = buf + OFS_START;
    hdr->start.year = t[0];
    hdr->start.month = t[1];
    hdr->start.day = t[2];
    hdr->start.hour = t[3];
    hdr->start.minute = t[4];
    hdr->start.second = t[5];

    hdr->format = inWav ? wavFormat : buf[OFS_FORMAT];
    hdr->mode = buf[OFS_MODE];
    hdr->flags = buf[OFS_FLAGS];
    if (!inWav) {
        hdr->headerSize = size;
        hdr->dataBytes = 0;
    }
    hdr->frequency = getU32(buf + OFS_FREQUENCY);
    hdr->srcId = getU32(buf + OFS_SRC_ID);
    hdr->dstId = getU32(buf + OFS_DST_ID);
    memcpy(hdr->callsign, buf + OFS_CALLSIGN, REC_CALLSIGN_SIZE);
    hdr->callsign[REC_CALLSIGN_SIZE - 1] = '\0';

    return 0;
}

uint32_t recFile_frameCount(const struct recHeader *hdr,
                            const uint32_t fileSize)
{
    const size_t frame = recFile_frameSize(hdr->format);

    if ((frame == 0) || (fileSize <= hdr->headerSize))
        return 0;

    uint32_t bytes = fileSize - hdr->headerSize;
    if ((hdr->dataBytes != 0) && (hdr->dataBytes < bytes))
        bytes = hdr->dataBytes;

    return bytes / (uint32_t)frame;
}

static const char *modeName(const struct recHeader *hdr)
{
    if (hdr->flags & REC_FLAG_MIC)
        return "mic";

    switch (hdr->mode) {
        case OPMODE_FM:
            return "fm";
        case OPMODE_M17:
            return "m17";
        case OPMODE_DMR:
            return "dmr";
        case OPMODE_DMR2:
            return "dmr2";
        case OPMODE_NXDN:
            return "nxdn";
        case OPMODE_YSF:
            return "ysf";
        default:
            return "rec";
    }
}

void recFile_name(const struct recHeader *hdr, const uint8_t suffix, char *name)
{
    const struct recTime *t = &hdr->start;
    const char *ext = "c2";
    if (recFile_isWav(hdr->format))
        ext = "wav";
    else if (hdr->format == REC_FORMAT_AMBE)
        ext = "amb";
    char tail[4] = "";

    // Fields out of range, as from a clock not set, cannot overflow the name
    if (suffix > 1)
        snprintf(tail, sizeof(tail), "_%u", suffix % 100U);

    snprintf(name, REC_NAME_SIZE, "%04u-%02u-%02u_%02u%02u_%s%s.%s",
             2000U + (t->year % 100U), t->month % 100U, t->day % 100U,
             t->hour % 100U, t->minute % 100U, modeName(hdr), tail, ext);
}

bool recFile_isRecording(const char *name)
{
    const char *dot = strrchr(name, '.');

    if (dot == NULL)
        return false;

    return (strcmp(dot, ".c2") == 0) || (strcmp(dot, ".amb") == 0)
        || (strcmp(dot, ".wav") == 0);
}

/*
 * G.711 mu-law, from the definition in the standard: sign, a 3-bit
 * segment and a 4-bit step, all inverted.
 */
uint8_t recFile_ulawEncode(int16_t sample)
{
    int32_t v = sample;
    uint8_t sign = 0;

    if (v < 0) {
        v = -v;
        sign = 0x80;
    }
    if (v > ULAW_CLIP)
        v = ULAW_CLIP;
    v += ULAW_BIAS;

    uint8_t segment = 7;
    for (int32_t mask = 0x4000; ((v & mask) == 0) && (segment > 0); mask >>= 1)
        segment--;

    const uint8_t step = (uint8_t)((v >> (segment + 3)) & 0x0F);
    return (uint8_t)~(sign | (segment << 4) | step);
}

size_t recFile_packWav(const uint8_t format, const int16_t *samples,
                       const size_t count, uint8_t *frame)
{
    size_t len = 0;

    for (size_t i = 0; i < count; i++) {
        const int16_t s = samples[i];
        if (format == REC_FORMAT_ULAW) {
            frame[len++] = recFile_ulawEncode(s);
        } else {
            frame[len++] = (uint8_t)s;
            frame[len++] = (uint8_t)((uint16_t)s >> 8);
        }
    }

    return len;
}

void recFile_unpackWav(const uint8_t format, const uint8_t *frame,
                       const size_t count, int16_t *samples)
{
    for (size_t i = 0; i < count; i++) {
        if (format == REC_FORMAT_ULAW)
            samples[i] = recFile_ulawDecode(frame[i]);
        else
            samples[i] = (int16_t)(frame[2 * i] | (frame[(2 * i) + 1] << 8));
    }
}

int16_t recFile_ulawDecode(uint8_t code)
{
    code = (uint8_t)~code;

    const uint8_t segment = (code >> 4) & 0x07;
    const int32_t step = code & 0x0F;
    const int32_t v = (((step << 3) + ULAW_BIAS) << segment) - ULAW_BIAS;

    return (int16_t)((code & 0x80) ? -v : v);
}
