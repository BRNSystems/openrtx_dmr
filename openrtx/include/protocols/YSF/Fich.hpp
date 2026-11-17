/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef YSF_FICH_H
#define YSF_FICH_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "protocols/YSF/Constants.hpp"
#include <array>
#include <cstdint>

namespace YSF
{

/**
 * Frame information channel: what a frame is and carries, in 32 bits. The
 * FrameEncoder and FrameDecoder add and check its CRC and its coding.
 */
class Fich
{
public:
    static constexpr size_t SIZE = 4; ///< Bytes, without the CRC.

    /**
     * Constructor: a V/D mode 2 communications frame, as Yaesu radios send
     * on simplex.
     */
    Fich();

    /**
     * Destructor.
     */
    ~Fich();

    /**
     * Back to the values of the constructor.
     */
    void reset();

    /**
     * @return the channel, as sent.
     */
    const std::array<uint8_t, SIZE> &data() const
    {
        return info;
    }

    /**
     * Load a received channel.
     *
     * @param data: the channel, as sent.
     */
    void setData(const std::array<uint8_t, SIZE> &data);

    FrameType frameType() const;
    void setFrameType(const FrameType type);

    /**
     * @return frame number within the superframe, 0 to frameTotal().
     */
    uint8_t frameNumber() const;
    void setFrameNumber(const uint8_t number);

    /**
     * @return the last frame number of a superframe.
     */
    uint8_t frameTotal() const;
    void setFrameTotal(const uint8_t total);

    DataType dataType() const;
    void setDataType(const DataType type);

    /**
     * @return digital group ID, 0 to 127.
     */
    uint8_t dgId() const;
    void setDgId(const uint8_t id);

private:
    std::array<uint8_t, SIZE> info; ///< The channel, as sent.
};

} // namespace YSF

#endif // YSF_FICH_H
