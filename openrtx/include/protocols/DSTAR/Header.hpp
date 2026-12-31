/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_HEADER_H
#define DSTAR_HEADER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/DSTAR/Constants.hpp"

namespace DSTAR
{

/**
 * Who calls whom, at the start of each transmission. Texts end with a NUL and
 * have no blanks at the end.
 */
struct Header {
    char rpt2[CALL_LENGTH + 1];     ///< Destination repeater.
    char rpt1[CALL_LENGTH + 1];     ///< Departure repeater.
    char ur[CALL_LENGTH + 1];       ///< Called station, "CQCQCQ".
    char my[CALL_LENGTH + 1];       ///< Calling station.
    char suffix[SUFFIX_LENGTH + 1]; ///< Free text after its callsign.
    uint8_t flags;                  ///< Flag 1, see Flag.

    /**
     * Read a header.
     *
     * @param bytes: as sent, its check already done.
     */
    void parse(const header_t &bytes);

    /**
     * Write a header.
     *
     * @param bytes: filled, the check included.
     */
    void build(header_t &bytes) const;
};

} // namespace DSTAR

#endif // DSTAR_HEADER_H
