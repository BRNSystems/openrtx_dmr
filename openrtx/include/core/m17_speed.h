/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_SPEED_H
#define M17_SPEED_H

/**
 * How the packet frames of M17 are sent, setting m17_speed and, but for the
 * first, the number sent in the link setup frame (docs/specs/m17-fast.md).
 * All but the first are of our own.
 */
enum m17Speed {
    M17_SPEED_NORMAL = 0, ///< As in the M17 specification: 25 bytes a frame.
    M17_SPEED_4800_4,     ///< 4800 symbols/s, 4 levels, less correction: 33.
    M17_SPEED_4800_8,     ///< 8 levels: 50.
    M17_SPEED_9600_4,     ///< 9600 symbols/s, 4 levels: 66.
    M17_SPEED_12000_4,    ///< 12000 symbols/s, 4 levels: 83.
    M17_SPEED_9600_8,     ///< 9600 symbols/s, 8 levels: 100.
    M17_SPEED_12000_8,    ///< 12000 symbols/s, 8 levels: 126.
    M17_SPEED_NUM,        ///< Number of speeds, not a speed.
    M17_SPEED_AUTO = M17_SPEED_NUM, ///< Setting: by what arrives.
};

#endif // M17_SPEED_H
