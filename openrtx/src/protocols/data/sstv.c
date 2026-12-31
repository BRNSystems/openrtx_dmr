/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/data/sstv.h"
#include "core/utils.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SSTV_HEADER_SEGMENTS 13U ///< Leaders, break and VIS code.
#define SSTV_SCAN_PIXELS 320U
#define SSTV_AMPLITUDE 12000.0f

/** What a line segment sends: a fixed tone or a scan of one component. */
enum sstv_scan {
    SSTV_SCAN_TONE = 0,
    SSTV_SCAN_RED,
    SSTV_SCAN_GREEN,
    SSTV_SCAN_BLUE,
    SSTV_SCAN_Y,
    SSTV_SCAN_RY,
    SSTV_SCAN_BY,
};

struct sstv_segment {
    uint32_t duration_us; ///< Length of the segment.
    uint16_t frequency;   ///< Tone of a SSTV_SCAN_TONE segment, Hz.
    uint8_t scan;         ///< An enum sstv_scan.
};

/** Timing of a mode: even and odd lines may differ (Robot 36, PD). */
struct sstv_timing {
    const struct sstv_segment *line[2]; ///< Segments of even, odd lines.
    const char *name;                   ///< Short name.
    uint16_t lines;                     ///< Picture lines.
    uint16_t start_sync_us;             ///< Sync before the first line, or 0.
    uint8_t segments[2];                ///< Segments per even, odd line.
    uint8_t vis;                        ///< VIS code.
    bool pair_chroma;                   ///< R-Y, B-Y are means of two lines.
};

#define TONE(us, hz) { (us), (hz), SSTV_SCAN_TONE }
#define SCAN(us, scan) { (us), 1500U, (scan) }

/*
 * All timings from JL Barber (N7CXI), "Proposal for SSTV Mode
 * Specifications", Dayton SSTV forum, 20 May 2000; "p." is the PDF page
 * (see docs/specs/sstv-rx.md for the link).
 *
 * "MARTIN MODES", p. 4: 4.862 ms sync, then green, blue and red scans of
 * 146.432 ms (M1) or 73.216 ms (M2), each after a 0.572 ms 1500 Hz porch,
 * and a last porch.
 */
// clang-format off: one segment per line
#define MARTIN_LINE(name, scan_us)               \
    static const struct sstv_segment name[] = {  \
        TONE(4862U, 1200U),                      \
        TONE(572U, 1500U),                       \
        SCAN((scan_us), SSTV_SCAN_GREEN),        \
        TONE(572U, 1500U),                       \
        SCAN((scan_us), SSTV_SCAN_BLUE),         \
        TONE(572U, 1500U),                       \
        SCAN((scan_us), SSTV_SCAN_RED),          \
        TONE(572U, 1500U),                       \
    }

MARTIN_LINE(MARTIN_1, 146432U);
MARTIN_LINE(MARTIN_2, 73216U);

/*
 * "SCOTTIE MODES", p. 3: a 9.0 ms starting sync before the first line only,
 * then each line: 1.5 ms 1500 Hz separator, green, separator, blue, 9.0 ms
 * sync, 1.5 ms 1500 Hz porch, red. Scans of 138.240 ms (S1), 88.064 ms (S2).
 */
#define SCOTTIE_START_US 9000U
#define SCOTTIE_LINE(name, scan_us)              \
    static const struct sstv_segment name[] = {  \
        TONE(1500U, 1500U),                      \
        SCAN((scan_us), SSTV_SCAN_GREEN),        \
        TONE(1500U, 1500U),                      \
        SCAN((scan_us), SSTV_SCAN_BLUE),         \
        TONE(9000U, 1200U),                      \
        TONE(1500U, 1500U),                      \
        SCAN((scan_us), SSTV_SCAN_RED),          \
    }

SCOTTIE_LINE(SCOTTIE_1, 138240U);
SCOTTIE_LINE(SCOTTIE_2, 88064U);

/*
 * "WRASSE SC2-180", p. 7: 5.5225 ms sync, 0.500 ms 1500 Hz porch, red, green
 * and blue scans of 235.000 ms. The sync is rounded to whole us: the line is
 * 0.7 ppm longer, far below the error of any clock.
 */
static const struct sstv_segment WRAASE_SC2_180[] = {
    TONE(5523U, 1200U),
    TONE(500U, 1500U),
    SCAN(235000U, SSTV_SCAN_RED),
    SCAN(235000U, SSTV_SCAN_GREEN),
    SCAN(235000U, SSTV_SCAN_BLUE),
};

/*
 * "ROBOT 36 COLOR", p. 5: 9.0 ms 1200 Hz sync, 3.0 ms 1500 Hz porch, 88 ms
 * Y, 4.5 ms separator (1500 Hz on even lines, 2300 Hz on odd), 1.5 ms
 * 1900 Hz porch, 44 ms R-Y (even lines) or B-Y (odd lines), averaged over
 * the two lines.
 */
static const struct sstv_segment ROBOT_36_EVEN[] = {
    TONE(9000U, 1200U),
    TONE(3000U, 1500U),
    SCAN(88000U, SSTV_SCAN_Y),
    TONE(4500U, 1500U),
    TONE(1500U, 1900U),
    SCAN(44000U, SSTV_SCAN_RY),
};

static const struct sstv_segment ROBOT_36_ODD[] = {
    TONE(9000U, 1200U),
    TONE(3000U, 1500U),
    SCAN(88000U, SSTV_SCAN_Y),
    TONE(4500U, 2300U),
    TONE(1500U, 1900U),
    SCAN(44000U, SSTV_SCAN_BY),
};

/*
 * "ROBOT 72 COLOR", p. 6: 9.0 ms 1200 Hz sync, 3.0 ms 1500 Hz porch, 138 ms
 * Y, 4.5 ms 1500 Hz separator, 1.5 ms 1900 Hz porch, 69 ms R-Y, 4.5 ms
 * 2300 Hz separator, 1.5 ms 1500 Hz porch, 69 ms B-Y.
 */
static const struct sstv_segment ROBOT_72[] = {
    TONE(9000U, 1200U),
    TONE(3000U, 1500U),
    SCAN(138000U, SSTV_SCAN_Y),
    TONE(4500U, 1500U),
    TONE(1500U, 1900U),
    SCAN(69000U, SSTV_SCAN_RY),
    TONE(4500U, 2300U),
    TONE(1500U, 1500U),
    SCAN(69000U, SSTV_SCAN_BY),
};

/*
 * "PD Modes", p. 9-10: two lines per 20.000 ms sync, with a 2.080 ms 1500 Hz
 * porch, Y of the first line, R-Y and B-Y averaged over the two, Y of the
 * second line. The second line is that last scan only, the same segment as
 * the Y of the first (PD_FIRST_Y).
 */
#define PD_FIRST_Y 2U
#define PD_LINE(name, scan_us)                   \
    static const struct sstv_segment name[] = {  \
        TONE(20000U, 1200U),                     \
        TONE(2080U, 1500U),                      \
        SCAN((scan_us), SSTV_SCAN_Y),            \
        SCAN((scan_us), SSTV_SCAN_RY),           \
        SCAN((scan_us), SSTV_SCAN_BY),           \
    }

PD_LINE(PD_50, 91520U);
PD_LINE(PD_90, 170240U);
PD_LINE(PD_120, 121600U);
PD_LINE(PD_160, 195584U);
PD_LINE(PD_180, 183040U);
PD_LINE(PD_240, 244480U);
PD_LINE(PD_290, 228800U);

#define PD_TIMING(segs, label, line_count, code)      \
    {                                                 \
        .line = { (segs), &(segs)[PD_FIRST_Y] },      \
        .name = (label),                              \
        .lines = (line_count),                        \
        .segments = { ARRAY_SIZE(segs), 1U },         \
        .vis = (code),                                \
        .pair_chroma = true,                          \
    }

// All lines of an RGB mode are alike
#define RGB_TIMING(segs, label, code, start_us)               \
    {                                                         \
        .line = { (segs), (segs) },                           \
        .name = (label),                                      \
        .lines = 256U,                                        \
        .start_sync_us = (start_us),                          \
        .segments = { ARRAY_SIZE(segs), ARRAY_SIZE(segs) },   \
        .vis = (code),                                        \
    }

// clang-format on

static const struct sstv_timing TIMINGS[SSTV_MODES] = {
    [SSTV_MODE_MARTIN_M1] = RGB_TIMING(MARTIN_1, "M1", 44U, 0U),
    [SSTV_MODE_ROBOT_36] = {
        .line = { ROBOT_36_EVEN, ROBOT_36_ODD },
        .name = "R36",
        .lines = 240U,
        .segments = { ARRAY_SIZE(ROBOT_36_EVEN), ARRAY_SIZE(ROBOT_36_ODD) },
        .vis = 8U,
        .pair_chroma = true,
    },
    [SSTV_MODE_ROBOT_72] = {
        .line = { ROBOT_72, ROBOT_72 },
        .name = "R72",
        .lines = 240U,
        .segments = { ARRAY_SIZE(ROBOT_72), ARRAY_SIZE(ROBOT_72) },
        .vis = 12U,
    },
    [SSTV_MODE_SCOTTIE_S1] = RGB_TIMING(SCOTTIE_1, "S1", 60U, SCOTTIE_START_US),
    [SSTV_MODE_SCOTTIE_S2] = RGB_TIMING(SCOTTIE_2, "S2", 56U, SCOTTIE_START_US),
    [SSTV_MODE_MARTIN_M2] = RGB_TIMING(MARTIN_2, "M2", 40U, 0U),
    [SSTV_MODE_PD_50] = PD_TIMING(PD_50, "PD50", 256U, 93U),
    [SSTV_MODE_PD_90] = PD_TIMING(PD_90, "PD90", 256U, 99U),
    [SSTV_MODE_PD_120] = PD_TIMING(PD_120, "PD120", 496U, 95U),
    [SSTV_MODE_PD_160] = PD_TIMING(PD_160, "PD160", 400U, 98U),
    [SSTV_MODE_PD_180] = PD_TIMING(PD_180, "PD180", 496U, 96U),
    [SSTV_MODE_PD_240] = PD_TIMING(PD_240, "PD240", 496U, 97U),
    [SSTV_MODE_PD_290] = PD_TIMING(PD_290, "PD290", 616U, 94U),
    [SSTV_MODE_SC2_180] = RGB_TIMING(WRAASE_SC2_180, "SC2-180", 55U, 0U),
};

static const struct sstv_segment *
line_segment(const struct sstv_encoder *encoder)
{
    const struct sstv_timing *timing = encoder->timing;

    return &timing->line[encoder->line & 1U][encoder->line_segment];
}

// Segments before the first line: a starting sync may follow the VIS code
static uint8_t header_segments(const struct sstv_encoder *encoder)
{
    if (encoder->timing->start_sync_us != 0U)
        return SSTV_HEADER_SEGMENTS + 1U;

    return SSTV_HEADER_SEGMENTS;
}

static uint32_t samples_for_us(const uint32_t duration_us,
                               const uint32_t sample_rate)
{
    return (uint32_t)(((uint64_t)duration_us * sample_rate + 500000U)
                      / 1000000U);
}

/*
 * Segment boundaries are placed on an absolute timeline, so that rounding each
 * segment to whole samples does not accumulate into a line-length error, which
 * the receiver would show as a slanted image.
 */
static void set_tone(struct sstv_encoder *encoder, const uint16_t frequency,
                     const uint32_t duration_us)
{
    encoder->phase_step =
        (uint32_t)(4294967296.0 * frequency / encoder->sample_rate);
    encoder->elapsed_us += duration_us;
    const uint32_t end = samples_for_us(encoder->elapsed_us,
                                        encoder->sample_rate);
    encoder->segment_samples = end - encoder->elapsed_samples;
    encoder->elapsed_samples = end;
    encoder->segment_sample = 0U;
}

static void set_header_segment(struct sstv_encoder *encoder)
{
    uint16_t frequency = 0U;
    uint32_t duration_us = 30000U;

    switch (encoder->header_segment) {
        case 0U:
        case 2U:
            frequency = 1900U;
            duration_us = 300000U;
            break;
        case 1U:
            frequency = 1200U;
            duration_us = 10000U;
            break;
        case 3U:
        case 12U:
            frequency = 1200U;
            break;
        case SSTV_HEADER_SEGMENTS:
            frequency = 1200U;
            duration_us = encoder->timing->start_sync_us;
            break;
        default: {
            const uint8_t vis = encoder->timing->vis;
            const uint8_t bit = encoder->header_segment - 4U;
            bool visBit = false;
            if (bit < 7U) {
                visBit = (vis & (1U << bit)) != 0U;
            } else {
                uint8_t oneCount = 0U;
                for (uint8_t i = 0U; i < 7U; i++)
                    oneCount += (vis >> i) & 1U;
                visBit = (oneCount & 1U) != 0U;
            }
            frequency = visBit ? 1100U : 1300U;
            break;
        }
    }

    set_tone(encoder, frequency, duration_us);
}

static void set_line_segment(struct sstv_encoder *encoder)
{
    const struct sstv_segment *segment = line_segment(encoder);

    set_tone(encoder, segment->frequency, segment->duration_us);
}

bool sstv_encoder_init_mode(struct sstv_encoder *encoder,
                            const enum sstv_mode mode, sstv_pixel_fn read_pixel,
                            void *ctx, const uint16_t image_width,
                            const uint16_t image_height,
                            const uint32_t sample_rate)
{
    if ((encoder == NULL) || ((unsigned int)mode >= SSTV_MODES)
        || (read_pixel == NULL) || (image_width == 0U)
        || (image_width > SSTV_MAX_SOURCE_WIDTH) || (image_height == 0U)
        || (image_height > SSTV_MAX_SOURCE_HEIGHT) || (sample_rate < 8000U)
        || (sample_rate > 96000U))
        return false;

    uint8_t *chroma = NULL;
    if (TIMINGS[mode].pair_chroma) {
        chroma = malloc(2U * SSTV_SCAN_PIXELS);
        if (chroma == NULL)
            return false;
    }

    memset(encoder, 0, sizeof(*encoder));
    encoder->timing = &TIMINGS[mode];
    encoder->read_pixel = read_pixel;
    encoder->ctx = ctx;
    encoder->chroma = chroma;
    encoder->sample_rate = sample_rate;
    encoder->source_width = image_width;
    encoder->source_height = image_height;
    encoder->cached_pixel = SSTV_SCAN_PIXELS;
    encoder->active = true;
    set_header_segment(encoder);
    return true;
}

bool sstv_encoder_init(struct sstv_encoder *encoder, sstv_pixel_fn read_pixel,
                       void *ctx, const uint16_t image_width,
                       const uint16_t image_height, const uint32_t sample_rate)
{
    return sstv_encoder_init_mode(encoder, SSTV_MODE_MARTIN_M1, read_pixel, ctx,
                                  image_width, image_height, sample_rate);
}

void sstv_encoder_terminate(struct sstv_encoder *encoder)
{
    free(encoder->chroma);
    encoder->chroma = NULL;
    encoder->active = false;
}

const char *sstv_mode_name(const enum sstv_mode mode)
{
    return TIMINGS[mode].name;
}

/*
 * Barber, Appendix B, p. 14, RGB to Y, R-Y, B-Y (ITU BT.601, 0.003906 is
 * 1/256), in integers: coefficients in thousandths, rounded to nearest.
 *   Y  =  16 + (65.738 R + 129.057 G + 25.064 B) / 256
 *   RY = 128 + (112.439 R - 94.154 G - 18.285 B) / 256
 *   BY = 128 + (-37.945 R - 74.494 G + 112.439 B) / 256
 */
static uint8_t component(const uint32_t rgb, const uint8_t scan)
{
    const int32_t r = (int32_t)((rgb >> 16) & 0xFFU);
    const int32_t g = (int32_t)((rgb >> 8) & 0xFFU);
    const int32_t b = (int32_t)(rgb & 0xFFU);
    int32_t sum = 0;
    int32_t offset = 128;

    switch (scan) {
        case SSTV_SCAN_RED:
            return (uint8_t)r;
        case SSTV_SCAN_GREEN:
            return (uint8_t)g;
        case SSTV_SCAN_BLUE:
            return (uint8_t)b;
        case SSTV_SCAN_Y:
            sum = 65738 * r + 129057 * g + 25064 * b;
            offset = 16;
            break;
        case SSTV_SCAN_RY:
            sum = 112439 * r - 94154 * g - 18285 * b;
            break;
        default:
            sum = -37945 * r - 74494 * g + 112439 * b;
            break;
    }

    // Every result is 16 to 240, so the rounded sum is never negative
    return (uint8_t)((sum + offset * 256000 + 128000) / 256000);
}

static uint16_t pixel_frequency(struct sstv_encoder *encoder,
                                const uint8_t scan)
{
    const uint32_t pixel = (uint32_t)((uint64_t)encoder->segment_sample
                                      * SSTV_SCAN_PIXELS
                                      / encoder->segment_samples);
    const uint16_t source_x = pixel * encoder->source_width / SSTV_SCAN_PIXELS;
    uint16_t line = encoder->line;
    const bool paired = encoder->chroma != NULL;
    const bool chroma = (scan == SSTV_SCAN_RY) || (scan == SSTV_SCAN_BY);
    if (paired && chroma)
        line |= 1U;
    const uint16_t source_y = (uint32_t)line * encoder->source_height
                            / encoder->timing->lines;
    const uint32_t rgb = encoder->read_pixel(encoder->ctx, source_x, source_y);
    uint8_t value = component(rgb, scan);

    /*
     * Cache both chroma channels during even-line Y. Its scan of 88 ms or
     * more has more than 320 samples even at the minimum rate, so every
     * pixel is cached. Read the odd row for R-Y and keep reading it for
     * odd-line Y and B-Y; file-backed sources never need to seek back to the
     * even row.
     */
    if (paired && (scan == SSTV_SCAN_Y) && !(line & 1U)
        && (pixel != encoder->cached_pixel)) {
        encoder->chroma[pixel] = component(rgb, SSTV_SCAN_RY);
        encoder->chroma[SSTV_SCAN_PIXELS + pixel] = component(rgb,
                                                              SSTV_SCAN_BY);
        encoder->cached_pixel = pixel;
    } else if (paired && (scan == SSTV_SCAN_RY)) {
        value = (encoder->chroma[pixel] + value + 1U) / 2U;
    } else if (paired && (scan == SSTV_SCAN_BY)) {
        value = (encoder->chroma[SSTV_SCAN_PIXELS + pixel] + value + 1U) / 2U;
    }

    return (uint16_t)(1500U + (uint32_t)value * 800U / 255U);
}

static void advance_segment(struct sstv_encoder *encoder)
{
    const uint8_t header = header_segments(encoder);

    if (encoder->header_segment < header) {
        encoder->header_segment++;
        if (encoder->header_segment < header) {
            set_header_segment(encoder);
            return;
        }
        encoder->line = 0U;
        encoder->line_segment = 0U;
        set_line_segment(encoder);
        return;
    }

    encoder->line_segment++;
    if (encoder->line_segment
        >= encoder->timing->segments[encoder->line & 1U]) {
        encoder->line_segment = 0U;
        encoder->line++;
        if (encoder->line >= encoder->timing->lines) {
            encoder->active = false;
            return;
        }
        encoder->cached_pixel = SSTV_SCAN_PIXELS;
    }
    set_line_segment(encoder);
}

size_t sstv_encoder_generate(struct sstv_encoder *encoder, int16_t *samples,
                             const size_t sample_capacity)
{
    if ((encoder == NULL) || (samples == NULL) || !encoder->active)
        return 0U;

    size_t produced = 0U;
    while ((produced < sample_capacity) && encoder->active) {
        if (encoder->header_segment >= header_segments(encoder)) {
            const uint8_t scan = line_segment(encoder)->scan;
            if (scan != SSTV_SCAN_TONE) {
                const uint16_t frequency = pixel_frequency(encoder, scan);
                encoder->phase_step =
                    (uint32_t)(4294967296.0 * frequency / encoder->sample_rate);
            }
        }

        const float phase =
            (float)((double)encoder->phase
                    * (2.0 * 3.14159265358979323846 / 4294967296.0));
        samples[produced++] = (int16_t)(SSTV_AMPLITUDE * sinf(phase));
        encoder->phase += encoder->phase_step;
        encoder->segment_sample++;
        if (encoder->segment_sample >= encoder->segment_samples)
            advance_segment(encoder);
    }

    return produced;
}

bool sstv_encoder_active(const struct sstv_encoder *encoder)
{
    return (encoder != NULL) && encoder->active;
}