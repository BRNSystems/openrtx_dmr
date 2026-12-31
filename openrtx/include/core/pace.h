/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PACE_H
#define PACE_H

#include "core/tune_target.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * PACE plan: how to reach each other when a way fails, docs/specs/emcom.md.
 * A line of the file is `letter,where,note`, quoted as core/csv.h; '#'
 * begins a comment:
 *
 *     P,Local repeater,Listen on the hour
 *     A,145.500,Simplex
 */

#define PACE_FILE "/config/pace.txt" ///< The plan.
#define PACE_NOTE_SIZE 48U           ///< Bytes of a note, with its NUL.

/**
 * The ways, in the order they are tried.
 */
enum paceWay {
    PACE_PRIMARY = 0,
    PACE_ALTERNATE,
    PACE_CONTINGENCY,
    PACE_EMERGENCY,
    PACE_WAYS, ///< Number of ways, not a way.
};

/**
 * One way.
 */
struct paceEntry {
    char where[TUNE_TARGET_SIZE]; ///< core/tune_target.h, empty: not planned.
    char note[PACE_NOTE_SIZE];    ///< May be empty.
};

/**
 * The plan.
 */
struct pacePlan {
    struct paceEntry entry[PACE_WAYS]; ///< By enum paceWay.
    uint16_t skipped;                  ///< Lines of the file refused.
};

/**
 * @param way: enum paceWay.
 * @return its name: "Primary".
 */
const char *pace_name(const uint8_t way);

/**
 * Take a line of the file.
 *
 * @param line: the line, changed.
 * @param plan: the plan it is added to.
 * @return 0, 1 for a comment or an empty line, -EINVAL for a line without a
 * way and where, or -EEXIST for a way that the plan has.
 */
int pace_parseLine(char *line, struct pacePlan *plan);

/**
 * Read the file.
 *
 * @param plan: filled with the plan.
 * @return 0, -ENOENT without the file, -ENOMEM or the file system's error.
 */
int pace_load(struct pacePlan *plan);

#ifdef __cplusplus
}
#endif

#endif // PACE_H
