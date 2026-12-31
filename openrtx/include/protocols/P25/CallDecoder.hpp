/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef P25_CALL_DECODER_H
#define P25_CALL_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/P25/Constants.hpp"

namespace P25
{

/**
 * Who calls whom.
 */
struct Call {
    uint32_t source;      ///< Radio calling, 0 while unknown.
    uint32_t destination; ///< Talkgroup or radio called.
    uint16_t accessCode;  ///< Network access code.
    uint16_t key;         ///< ID of the key.
    uint8_t algorithm;    ///< Encryption, CLEAR for none, 0 while unknown.
    bool individual;      ///< One radio is called, not a group.
    bool emergency;       ///< Emergency call.
};

/**
 * Reads the calls out of data units. The words are repeated in each
 * superframe: they are averaged and count once the result stays the same,
 * which takes the place of their error correction.
 */
class CallDecoder
{
public:
    static constexpr uint8_t CLEAR = 0x80; ///< Algorithm: not encrypted.

    /**
     * What a data unit brought.
     */
    enum class Event : uint8_t {
        NONE, ///< Nothing for a voice call.
        CALL, ///< A call goes on, see call().
        END,  ///< It ended.
    };

    /**
     * Constructor.
     */
    CallDecoder();

    /**
     * Destructor.
     */
    ~CallDecoder();

    /**
     * Forget the call.
     */
    void reset();

    /**
     * Take a data unit.
     *
     * @param id: what it is.
     * @param accessCode: of its network identifier.
     * @param unit: symbols of a voice unit.
     */
    Event take(const UnitId id, const uint16_t accessCode,
               const softUnit_t &unit);

    /**
     * @return the call.
     */
    const Call &call() const;

private:
    /**
     * A word that is sent again and again.
     */
    struct Word {
        std::array<int16_t, CONTROL_BITS> sum; ///< Soft bits, ones positive.
        std::array<uint8_t, CONTROL_BITS / 8> bytes; ///< What they say.
        bool seen;                                   ///< There was one.
    };

    /**
     * Add a repetition to a word.
     *
     * @param word: the word.
     * @param unit: voice unit it is in.
     * @param first: its first group of six bits.
     * @param bits: its length.
     * @return true if it reads as before.
     */
    static bool add(Word &word, const softUnit_t &unit, const size_t first,
                    const size_t bits);

    /**
     * Read the link control word.
     */
    void readControl();

    /**
     * Read the encryption sync word.
     */
    void readEncryption();

    Word control;    ///< Link control word.
    Word encryption; ///< Algorithm and key.
    Call current;    ///< The call.
};

} // namespace P25

#endif // P25_CALL_DECODER_H
