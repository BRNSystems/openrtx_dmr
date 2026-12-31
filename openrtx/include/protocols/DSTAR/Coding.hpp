/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_CODING_H
#define DSTAR_CODING_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/DSTAR/Constants.hpp"

namespace DSTAR
{

/**
 * Channel coding of D-STAR: check, convolutional code, interleaver and
 * scrambler of the header, scrambler of the data frames.
 */
class Coding
{
public:
    /**
     * Constructor.
     */
    Coding();

    /**
     * Destructor.
     */
    ~Coding();

    /**
     * CRC of the header and of D-PRS lines, sent low byte first in a header.
     *
     * @param data: bytes.
     * @param length: how many.
     */
    static uint16_t check(const uint8_t *data, const size_t length);

    /**
     * Encode a header.
     *
     * @param header: bytes, the check included.
     * @param sent: filled with the bits on the air, the first in bit 0.
     */
    static void encodeHeader(const header_t &header, headerBits_t &sent);

    /**
     * Decode a header.
     *
     * @param soft: received bits; changed.
     * @param header: filled with the bytes.
     * @return true if its check is right.
     */
    static bool decodeHeader(softHeader_t &soft, header_t &header);

    /**
     * Scramble or descramble a data frame.
     *
     * @param data: the frame.
     */
    static void scramble(data_t &data);
};

} // namespace DSTAR

#endif // DSTAR_CODING_H
