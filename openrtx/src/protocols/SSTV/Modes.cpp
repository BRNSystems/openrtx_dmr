/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/SSTV/Modes.hpp"
#include "core/utils.h"

using namespace SSTV;

/*
 * All values from JL Barber (N7CXI), "Proposal for SSTV Mode
 * Specifications", Dayton SSTV forum, 20 May 2000; section and PDF page of
 * each in docs/specs/sstv-rx.md. Times in ns.
 */

static constexpr uint32_t ms(const double value)
{
    return static_cast<uint32_t>(value * 1000000.0 + 0.5);
}

// "MARTIN MODES", p. 4: sync, porch, G, separator, B, separator, R, separator
static constexpr uint32_t MARTIN_SYNC = ms(4.862);
static constexpr uint32_t MARTIN_PORCH = ms(0.572);

static constexpr uint32_t martinScan(const uint8_t index, const uint32_t scan)
{
    return MARTIN_SYNC + MARTIN_PORCH + index * (scan + MARTIN_PORCH);
}

static constexpr uint32_t M1_SCAN = ms(146.432);
static constexpr uint32_t M2_SCAN = ms(73.216);

static constexpr Scan MARTIN_1[] = {
    { martinScan(0, M1_SCAN), M1_SCAN, GREEN, 0 },
    { martinScan(1, M1_SCAN), M1_SCAN, BLUE, 0 },
    { martinScan(2, M1_SCAN), M1_SCAN, RED, 1 },
};

static constexpr Scan MARTIN_2[] = {
    { martinScan(0, M2_SCAN), M2_SCAN, GREEN, 0 },
    { martinScan(1, M2_SCAN), M2_SCAN, BLUE, 0 },
    { martinScan(2, M2_SCAN), M2_SCAN, RED, 1 },
};

/*
 * "SCOTTIE MODES", p. 3: separator, G, separator, B, sync, porch, R. The
 * frame starts at the sync, so G and B belong to the next line, and red
 * completes the line. The first line has a "starting" sync before its G:
 * a virtual frame that starts (scan + separator) before the end of the VIS
 * puts that G exactly where the normal frame layout has it.
 */
static constexpr uint32_t SCOTTIE_SYNC = ms(9.0);
static constexpr uint32_t SCOTTIE_GAP = ms(1.5);

static constexpr uint32_t scottieScan(const uint8_t index, const uint32_t scan)
{
    return SCOTTIE_SYNC + SCOTTIE_GAP + index * (scan + SCOTTIE_GAP);
}

static constexpr uint32_t S1_SCAN = ms(138.240);
static constexpr uint32_t S2_SCAN = ms(88.064);

static constexpr Scan SCOTTIE_1[] = {
    { scottieScan(0, S1_SCAN), S1_SCAN, RED, 1 },
    { scottieScan(1, S1_SCAN), S1_SCAN, GREEN, 0 },
    { scottieScan(2, S1_SCAN), S1_SCAN, BLUE, 0 },
};

static constexpr Scan SCOTTIE_2[] = {
    { scottieScan(0, S2_SCAN), S2_SCAN, RED, 1 },
    { scottieScan(1, S2_SCAN), S2_SCAN, GREEN, 0 },
    { scottieScan(2, S2_SCAN), S2_SCAN, BLUE, 0 },
};

/*
 * "ROBOT 36 COLOR", p. 5: sync 9.0, porch 3.0, Y 88.0, separator 4.5, porch
 * 1.5, chroma 44 (R-Y on even lines, B-Y on odd). Two lines per frame.
 */
static constexpr Scan ROBOT_36[] = {
    { ms(12.0), ms(88.0), LUMA, 0 },
    { ms(106.0), ms(44.0), CHROMA_R, 0 },
    { ms(162.0), ms(88.0), LUMA_2, 0 },
    { ms(256.0), ms(44.0), CHROMA_B, 2 },
};

/*
 * "ROBOT 72 COLOR", p. 6: sync 9.0, porch 3.0, Y 138, separator 4.5, porch
 * 1.5, R-Y 69, separator 4.5, porch 1.5, B-Y 69.
 */
static constexpr Scan ROBOT_72[] = {
    { ms(12.0), ms(138.0), LUMA, 0 },
    { ms(156.0), ms(69.0), CHROMA_R, 0 },
    { ms(231.0), ms(69.0), CHROMA_B, 1 },
};

// "WRASSE SC2-180", p. 7: sync 5.5225, porch 0.500, R, G, B of 235.000
static constexpr uint32_t SC2_SCAN = ms(235.0);
static constexpr uint32_t SC2_START = ms(5.5225) + ms(0.5);

static constexpr Scan WRAASE_SC2_180[] = {
    { SC2_START, SC2_SCAN, RED, 0 },
    { SC2_START + SC2_SCAN, SC2_SCAN, GREEN, 0 },
    { SC2_START + 2U * SC2_SCAN, SC2_SCAN, BLUE, 1 },
};

/*
 * "PD Modes", p. 9-10: sync 20.000, porch 2.080, Y (odd line), R-Y, B-Y,
 * Y (even line), two lines per frame.
 */
static constexpr uint32_t PD_SYNC = ms(20.0);
static constexpr uint32_t PD_START = PD_SYNC + ms(2.080);

#define PD_SCANS(name, scan)                           \
    static constexpr Scan name[] = {                   \
        { PD_START, scan, LUMA, 0 },                   \
        { PD_START + (scan), scan, CHROMA_R, 0 },      \
        { PD_START + 2U * (scan), scan, CHROMA_B, 0 }, \
        { PD_START + 3U * (scan), scan, LUMA_2, 2 },   \
    }

PD_SCANS(PD_50, ms(91.520));
PD_SCANS(PD_90, ms(170.240));
PD_SCANS(PD_120, ms(121.600));
PD_SCANS(PD_160, ms(195.584));
PD_SCANS(PD_180, ms(183.040));
PD_SCANS(PD_240, ms(244.480));
PD_SCANS(PD_290, ms(228.800));

static constexpr uint32_t pdPeriod(const uint32_t scan)
{
    return PD_START + 4U * scan;
}

static constexpr Mode MODES[] = {
    { "M1", MARTIN_1, MARTIN_SYNC + 4U * MARTIN_PORCH + 3U * M1_SCAN,
      MARTIN_SYNC, 0, 256U, 44U, 3U, 1U, ColorSpace::RGB },
    { "M2", MARTIN_2, MARTIN_SYNC + 4U * MARTIN_PORCH + 3U * M2_SCAN,
      MARTIN_SYNC, 0, 256U, 40U, 3U, 1U, ColorSpace::RGB },
    { "S1", SCOTTIE_1, SCOTTIE_SYNC + 3U * SCOTTIE_GAP + 3U * S1_SCAN,
      SCOTTIE_SYNC, -static_cast<int32_t>(S1_SCAN + SCOTTIE_GAP), 256U, 60U, 3U,
      1U, ColorSpace::RGB },
    { "S2", SCOTTIE_2, SCOTTIE_SYNC + 3U * SCOTTIE_GAP + 3U * S2_SCAN,
      SCOTTIE_SYNC, -static_cast<int32_t>(S2_SCAN + SCOTTIE_GAP), 256U, 56U, 3U,
      1U, ColorSpace::RGB },
    { "R36", ROBOT_36, ms(300.0), ms(9.0), 0, 240U, 8U, 4U, 2U,
      ColorSpace::YCRCB },
    { "R72", ROBOT_72, ms(300.0), ms(9.0), 0, 240U, 12U, 3U, 1U,
      ColorSpace::YCRCB },
    { "SC2-180", WRAASE_SC2_180, SC2_START + 3U * SC2_SCAN, ms(5.5225), 0, 256U,
      55U, 3U, 1U, ColorSpace::RGB },
    { "PD50", PD_50, pdPeriod(ms(91.520)), PD_SYNC, 0, 256U, 93U, 4U, 2U,
      ColorSpace::YCRCB },
    { "PD90", PD_90, pdPeriod(ms(170.240)), PD_SYNC, 0, 256U, 99U, 4U, 2U,
      ColorSpace::YCRCB },
    { "PD120", PD_120, pdPeriod(ms(121.600)), PD_SYNC, 0, 496U, 95U, 4U, 2U,
      ColorSpace::YCRCB },
    { "PD160", PD_160, pdPeriod(ms(195.584)), PD_SYNC, 0, 400U, 98U, 4U, 2U,
      ColorSpace::YCRCB },
    { "PD180", PD_180, pdPeriod(ms(183.040)), PD_SYNC, 0, 496U, 96U, 4U, 2U,
      ColorSpace::YCRCB },
    { "PD240", PD_240, pdPeriod(ms(244.480)), PD_SYNC, 0, 496U, 97U, 4U, 2U,
      ColorSpace::YCRCB },
    { "PD290", PD_290, pdPeriod(ms(228.800)), PD_SYNC, 0, 616U, 94U, 4U, 2U,
      ColorSpace::YCRCB },
};

const Mode *SSTV::findMode(const uint8_t vis)
{
    for (size_t i = 0; i < ARRAY_SIZE(MODES); i++) {
        if (MODES[i].vis == vis)
            return &MODES[i];
    }

    return nullptr;
}
