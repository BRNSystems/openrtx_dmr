/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSK_ID_DECODER_H
#define MSK_ID_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

#include "protocols/data/MskDemodulator.hpp"
#include "protocols/data/MskFrameSync.hpp"

/**
 * Decoder of the caller IDs that analog radios send as a burst of data:
 * MDC1200 and FleetSync (docs/specs/msk-id.md).
 */
class MskIdDecoder
{
public:
    static constexpr size_t ID_BYTES = 12; ///< Two numbers, a dash and a NUL.

    /**
     * Constructor.
     *
     * @param mdc1200: look for MDC1200.
     * @param fleetsync: look for FleetSync.
     */
    MskIdDecoder(const bool mdc1200, const bool fleetsync);

    /**
     * Destructor.
     */
    ~MskIdDecoder();

    /**
     * Take received samples.
     *
     * @param samples: audio at 8 kHz.
     * @param count: number of samples.
     * @return true if an ID was received in these samples, see id().
     */
    bool update(const int16_t *samples, const size_t count);

    /**
     * @return the last ID, NUL terminated: four hexadecimal digits for
     * MDC1200, with " EMERG" for an emergency; fleet and unit for FleetSync;
     * empty before the first.
     */
    const char *id() const
    {
        return lastId.data();
    }

    /**
     * @return true if the last ID came with an MDC1200 emergency.
     */
    bool isEmergency() const
    {
        return emergency;
    }

private:
    /**
     * Take a received MDC1200 frame.
     *
     * @return true if it has an ID.
     */
    bool takeMdc1200();

    /**
     * Take a received FleetSync frame.
     *
     * @return true if it has an ID.
     */
    bool takeFleetsync();

    MskDemodulator demodulator;
    MskFrameSync mdcSync;
    MskFrameSync fleetSync;
    std::array<char, ID_BYTES> lastId;
    bool emergency;
    const bool mdcOn;
    const bool fleetOn;
};

#endif // MSK_ID_DECODER_H
