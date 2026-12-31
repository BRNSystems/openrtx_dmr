/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_POSITION_READER_H
#define DSTAR_POSITION_READER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/aprs_stations.h"
#include "protocols/DSTAR/Constants.hpp"

namespace DSTAR
{

/**
 * Finds positions in the lines of the slow data: NMEA sentences of the GPS
 * receiver, and D-PRS, which are APRS reports behind a check.
 */
class PositionReader
{
public:
    /**
     * Constructor.
     */
    PositionReader();

    /**
     * Destructor.
     */
    ~PositionReader();

    /**
     * Read a line.
     *
     * @param line: NUL terminated.
     * @param caller: callsign of the header, for a line without one.
     * @param station: filled with who is where.
     * @return true if there was a position in it.
     */
    bool read(const char *line, const char *caller,
              struct aprs_station &station);

private:
    /**
     * Read a D-PRS line, after its "$$CRC".
     */
    bool readDprs(const char *line, struct aprs_station &station);

    /**
     * Read an NMEA sentence.
     */
    static bool readNmea(const char *line, struct aprs_station &station);

    uint16_t lastSum; ///< Check computed over the last D-PRS line.
};

} // namespace DSTAR

#endif // DSTAR_POSITION_READER_H
