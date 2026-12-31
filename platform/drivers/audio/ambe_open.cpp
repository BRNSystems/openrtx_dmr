/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * AMBE+2 and AMBE vocoder from free software, in place of the TYT codec: the
 * mbelib-neo decoder and the OP25 encoder, as packaged by OpenDMR, in
 * lib/openambe. See lib/openambe/README.md for the origin and the changes.
 *
 * Frames are in DMR air order, the order the HR_C6000 exchanges over its
 * voice interface.
 */

#include "core/ambe.h"
#include "mbeenc.h"
#include <errno.h>
#include <new>
#include <string.h>
#ifdef ENABLE_STDIO
#include <miosix.h>
#include <stdio.h>
#endif

/*
 * Air bit n of a frame goes to cell AIR_TO_CELL[n] of the decoder's [4][24]
 * bit planes (row * 24 + column). Inverse of OP25's DMR_A/B/C_TABLE, checked
 * against the DSD DMR tables (rW, rX, rY, rZ).
 */
static constexpr uint8_t AIR_TO_CELL[72] = {
    23, 5,  34, 51, 22, 4,  33, 50, 21, 3,  32, 49, 20, 2,  31, 48, 19, 1,
    30, 85, 18, 0,  29, 84, 17, 46, 28, 83, 16, 45, 27, 82, 15, 44, 26, 81,
    14, 43, 25, 80, 13, 42, 24, 79, 12, 41, 58, 78, 11, 40, 57, 77, 10, 39,
    56, 76, 9,  38, 55, 75, 8,  37, 54, 74, 7,  36, 53, 73, 6,  35, 52, 72,
};

/*
 * The same for D-STAR: inverse of d_list of OP25, with the rows as they are in
 * mbelib. Bit 47 is the parity of the second word, which mbelib does not use.
 */
static constexpr uint8_t DSTAR_AIR_TO_CELL[72] = {
    10, 22, 83, 57, 34, 46, 11, 23, 32, 44, 9,  21, 82, 56, 33, 45, 80, 54,
    31, 43, 8,  20, 81, 55, 6,  18, 79, 53, 30, 42, 7,  19, 28, 40, 5,  17,
    78, 52, 29, 41, 76, 50, 27, 39, 4,  16, 77, 51, 2,  14, 75, 49, 26, 38,
    3,  15, 24, 36, 1,  13, 74, 48, 25, 37, 72, 84, 58, 35, 0,  12, 73, 85,
};

/*
 * Unvoiced synthesis quality, 1 to 64: the mbelib default, also OpenDMR's.
 */
static constexpr int UV_QUALITY = 3;
static constexpr size_t ERR_STR_SIZE = 64;

/*
 * Of the codec thread: encoding took 4212 bytes on an MD-UV390, decoding
 * takes about 3300 by the call graph (scripts/stack_depth.py).
 */
static constexpr size_t STACK_SIZE = 8192;

struct openAmbe {
    MBEEncoder *encoder;
    mbe_parms cur;
    mbe_parms prev;
    mbe_parms prevEnhanced;
};

static struct openAmbe *st;

#ifdef ENABLE_STDIO
struct ambeTiming {
    uint32_t frames;
    uint32_t maxCycles;
    uint64_t sumCycles;
};

static struct ambeTiming decTiming;
static struct ambeTiming encTiming;

static void timingAdd(struct ambeTiming *t, const uint32_t start)
{
    uint32_t cycles = DWT->CYCCNT - start;
    t->frames++;
    t->sumCycles += cycles;
    if (cycles > t->maxCycles)
        t->maxCycles = cycles;
}

static void timingPrint(const char *name, struct ambeTiming *t)
{
    // Cycle counter at 168 MHz
    uint32_t avgUs = t->frames ? (uint32_t)(t->sumCycles / t->frames) / 168 : 0;
    printf("ambe open %s: %lu frames, avg %lu us, max %lu us (of 20000)\r\n",
           name, (unsigned long)t->frames, (unsigned long)avgUs,
           (unsigned long)(t->maxCycles / 168));
    memset(t, 0x00, sizeof(*t));
}
#endif

static void ambe_reset(void)
{
    mbe_initMbeParms(&st->cur, &st->prev, &st->prevEnhanced);

    // MBEEncoder has no reset: construct it again in place
    st->encoder->~MBEEncoder();
    new (st->encoder) MBEEncoder();
}

static int ambe_init(void)
{
    st = new (std::nothrow) openAmbe;
    if (st == NULL)
        return -ENOMEM;

    st->encoder = new (std::nothrow) MBEEncoder();
    if (st->encoder == NULL)
        goto error;

    // The encoder also decodes its own output to track the model state
    if (mbe_initResources() != 0)
        goto error;

    ambe_reset();
    return 0;

error:
    delete st->encoder;
    delete st;
    st = NULL;
    return -ENOMEM;
}

static void ambe_terminate(void)
{
    if (st == NULL)
        return;

    mbe_freeResources();
    delete st->encoder;
    delete st;
    st = NULL;
}

static void ambe_decodeDstar(const uint8_t *frame, int16_t *pcm)
{
    char planes[4][24];
    char *cells = &planes[0][0];
    char voice[49];
    char errStr[ERR_STR_SIZE];
    int errs;
    int errs2;

    memset(planes, 0x00, sizeof(planes));
    for (size_t n = 0; n < 72; n++)
        cells[DSTAR_AIR_TO_CELL[n]] = (frame[n >> 3] >> (n & 7)) & 1;

    mbe_processAmbe3600x2400Frame(pcm, &errs, &errs2, errStr, planes, voice,
                                  &st->cur, &st->prev, &st->prevEnhanced,
                                  UV_QUALITY);
}

static void ambe_encodeDstar(int16_t *pcm, uint8_t *frame)
{
    st->encoder->encode_dstar_frame(pcm, frame);
}

static void ambe_decode(const uint8_t *frame, int16_t *pcm)
{
    char planes[4][24];
    char *cells = &planes[0][0];
    char voice[49];
    char errStr[ERR_STR_SIZE];
    int errs;
    int errs2;

#ifdef ENABLE_STDIO
    uint32_t start = DWT->CYCCNT;
#endif

    memset(planes, 0x00, sizeof(planes));
    for (size_t n = 0; n < 72; n++)
        cells[AIR_TO_CELL[n]] = (frame[n >> 3] >> (7 - (n & 7))) & 1;

    mbe_processAmbe3600x2450Frame(pcm, &errs, &errs2, errStr, planes, voice,
                                  &st->cur, &st->prev, &st->prevEnhanced,
                                  UV_QUALITY);

#ifdef ENABLE_STDIO
    timingAdd(&decTiming, start);
#endif
}

static void ambe_encode(int16_t *pcm, uint8_t *frame)
{
#ifdef ENABLE_STDIO
    uint32_t start = DWT->CYCCNT;
#endif

    st->encoder->encode_dmr_frame(pcm, frame);

#ifdef ENABLE_STDIO
    timingAdd(&encTiming, start);
#endif
}

// C++14 has no designated initializers: in struct vocoder_ops order
const struct vocoder_ops ambe_ops = {
    ambe_init,      // init
    ambe_reset,     // reset
    ambe_terminate, // terminate
    ambe_encode,    // encode
    ambe_decode,    // decode
    STACK_SIZE,     // stackSize
};

const struct vocoder_ops ambeDstar_ops = {
    ambe_init,        // init
    ambe_reset,       // reset
    ambe_terminate,   // terminate
    ambe_encodeDstar, // encode
    ambe_decodeDstar, // decode
    STACK_SIZE,       // stackSize
};

#ifdef ENABLE_STDIO
void ambe_printStats(void)
{
    if (decTiming.frames != 0)
        timingPrint("decode", &decTiming);
    if (encTiming.frames != 0)
        timingPrint("encode", &encTiming);
}
#endif
