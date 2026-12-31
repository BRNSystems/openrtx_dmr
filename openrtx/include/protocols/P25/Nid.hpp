/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef P25_NID_H
#define P25_NID_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/P25/Constants.hpp"

namespace P25
{

/**
 * Network identifier after each frame sync: 12 bits of network access code and
 * the ID of the data unit, in a BCH code of 63 bits with a parity bit.
 */
class Nid
{
public:
    /**
     * Constructor.
     */
    Nid();

    /**
     * Destructor.
     */
    ~Nid();

    /**
     * Encode.
     *
     * @param value: access code times 16, plus the data unit ID.
     * @return the code word, the first bit on the air in bit 63.
     */
    static uint64_t encode(const uint16_t value);

    /**
     * Decode.
     *
     * @param word: received code word.
     * @return false if it is none of a known data unit.
     */
    bool decode(const uint64_t word);

    /**
     * @return network access code of the last good one.
     */
    uint16_t accessCode() const;

    /**
     * @return data unit ID of the last good one.
     */
    UnitId unit() const;

private:
    /**
     * Compare with the code words of all data units of an access code.
     *
     * @param word: received code word.
     * @param code: access code.
     * @param errors: wrong bits to accept.
     */
    bool match(const uint64_t word, const uint16_t code, const int errors);

    static constexpr int MAX_ERRORS = 11;       ///< That the code corrects.
    static constexpr int MAX_SEARCH_ERRORS = 8; ///< With an unknown code.
    static constexpr uint16_t ACCESS_CODES = 4096;

    uint16_t lastCode; ///< Access code.
    UnitId lastUnit;   ///< Data unit ID.
};

} // namespace P25

#endif // P25_NID_H
