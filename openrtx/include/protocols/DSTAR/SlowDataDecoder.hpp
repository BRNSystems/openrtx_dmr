/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DSTAR_SLOW_DATA_DECODER_H
#define DSTAR_SLOW_DATA_DECODER_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/DSTAR/Header.hpp"

namespace DSTAR
{

/**
 * Reads what comes along with the voice in the data frames: the message of 20
 * letters, lines of text (positions) and the repeated header.
 */
class SlowDataDecoder
{
public:
    /**
     * What a data frame completed.
     */
    enum class Event : uint8_t {
        NONE,   ///< Nothing.
        TEXT,   ///< The message, see text().
        LINE,   ///< A line, see line().
        HEADER, ///< The header, its check right, see header().
    };

    /**
     * Constructor.
     */
    SlowDataDecoder();

    /**
     * Destructor.
     */
    ~SlowDataDecoder();

    /**
     * Forget everything, for a new transmission.
     */
    void reset();

    /**
     * Take a data frame.
     *
     * @param data: as received, scrambled.
     * @param place: place of its frame after the data sync, from 1.
     */
    Event take(const data_t &data, const size_t place);

    /**
     * @return the message, NUL terminated.
     */
    const char *text() const;

    /**
     * @return the last line, without its end, NUL terminated.
     */
    const char *line() const;

    /**
     * @return the repeated header.
     */
    const header_t &header() const;

    /**
     * @return true while the voice frames carry data as well, which must not
     * be played.
     */
    bool isFastData() const;

private:
    static constexpr size_t BLOCK_BYTES = 2 * DATA_BYTES;
    static constexpr size_t PART_BYTES = BLOCK_BYTES - 1;
    static constexpr size_t LINE_SIZE = 128;

    /**
     * Read a block of two data frames.
     */
    Event takeBlock();

    /**
     * Read a part of the message.
     */
    Event takeText(const size_t part);

    /**
     * Read bytes of a line.
     */
    Event takeLine(const size_t length);

    /**
     * Read a part of the header.
     */
    Event takeHeader(const size_t length);

    std::array<uint8_t, BLOCK_BYTES> block; ///< Its mini header first.
    header_t headerBytes;                   ///< Header being collected.
    char message[TEXT_LENGTH + 1];          ///< Message being collected.
    char chars[LINE_SIZE];                  ///< Line being collected.
    size_t used;                            ///< Letters in the line.
    size_t headerUsed;                      ///< Bytes of the header.
    uint8_t parts;  ///< Parts of the message, a bit each.
    bool firstHalf; ///< The first half of block is there.
    bool ended;     ///< The line in chars was read.
    bool fast;      ///< Fast data is being sent.
};

} // namespace DSTAR

#endif // DSTAR_SLOW_DATA_DECODER_H
