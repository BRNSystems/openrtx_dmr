/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SSTV_MODES_H
#define SSTV_MODES_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstddef>
#include <cstdint>

namespace SSTV
{

/**
 * Line buffer a scan is written to. RGB modes use the first three, Y/R-Y/B-Y
 * modes all four: the second luma is the second line of a two-line frame.
 */
enum Channel : uint8_t {
    RED = 0,
    GREEN = 1,
    BLUE = 2,
    LUMA = 0,
    CHROMA_R = 1,
    CHROMA_B = 2,
    LUMA_2 = 3,
    NUM_CHANNELS = 4,
};

/** Colour encoding of a mode. */
enum class ColorSpace : uint8_t {
    RGB,   ///< Barber, Appendix A.
    YCRCB, ///< Barber, Appendix B.
};

/** One scan of a frame, times counted from the start of the frame's sync. */
struct Scan {
    uint32_t start;  ///< Start, in ns.
    uint32_t length; ///< Length, in ns.
    uint8_t channel; ///< Line buffer, an `enum Channel`.
    uint8_t emit;    ///< Lines complete when this scan ends (0, 1 or 2).
};

/**
 * Timing of an SSTV mode, from JL Barber, "Proposal for SSTV Mode
 * Specifications", Dayton SSTV forum, 2000 (see docs/specs/sstv-rx.md).
 * A frame is the stretch between two syncs: one line, or two lines in the
 * Robot 36 and PD modes.
 */
struct Mode {
    const char *name;      ///< Short name, for the display.
    const Scan *scans;     ///< Scans of one frame, in time order.
    uint32_t period;       ///< Frame period, in ns.
    uint32_t sync;         ///< Sync pulse length, in ns.
    int32_t firstFrame;    ///< Start of the first frame after the VIS, in ns.
    uint16_t lines;        ///< Picture lines.
    uint8_t vis;           ///< VIS code.
    uint8_t numScans;      ///< Entries in scans.
    uint8_t linesPerFrame; ///< 1 or 2.
    ColorSpace colorSpace; ///< Colour encoding.
};

/**
 * Look up a mode by its VIS code.
 *
 * @param vis: seven-bit VIS code.
 * @return the mode, or nullptr when not supported.
 */
const Mode *findMode(const uint8_t vis);

} // namespace SSTV

#endif // SSTV_MODES_H
