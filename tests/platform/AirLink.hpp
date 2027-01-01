/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AIR_LINK_H
#define AIR_LINK_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>

/**
 * Connection of a virtual radio to scripts/m17_air.py, which is the channel:
 * a simulated one or an SDR. Messages both ways are a header of 8 bytes and
 * 16 bit samples, little endian (docs/specs/m17-test-net.md).
 *
 * The blocks received are the clock of the radio as well: one each BLOCK_MS.
 */
class AirLink
{
public:
    static constexpr uint32_t BLOCK_MS = 20; ///< Length of a received block.
    static constexpr uint32_t RX_RATE =
        24000;                               ///< Received, samples per second.
    static constexpr uint32_t TX_RATE = 48000; ///< Sent, samples per second.

    /**
     * Constructor.
     */
    AirLink();

    /**
     * Destructor.
     */
    ~AirLink();

    /**
     * Connect to the channel and start receiving.
     *
     * @param host: name or address.
     * @param port: TCP port, as text.
     * @return 0 or a negative errno value.
     */
    int open(const char *host, const char *port);

    /**
     * Forget what was received so far.
     */
    void flush();

    /**
     * Get received baseband, waiting for it.
     *
     * @param samples: filled.
     * @param count: how many.
     * @return false if the channel is gone.
     */
    bool receive(int16_t *samples, const size_t count);

    /**
     * Send baseband. Waits while more than AHEAD_MS of it is not on the air.
     *
     * @param samples: the baseband.
     * @param count: how many samples.
     * @return false if the channel is gone.
     */
    bool send(const int16_t *samples, const size_t count);

    /**
     * End the transmission.
     *
     * @param now: drop what is not on the air yet, else wait for its end.
     */
    void endTx(const bool now);

    /**
     * @return level of the last block received, dBm.
     */
    int16_t level() const;

    /**
     * @return false once the channel is gone.
     */
    bool isOpen() const;

private:
    /**
     * Header of a message.
     */
    struct Header {
        uint8_t type;   ///< enum class Type.
        uint8_t reserved;
        uint16_t count; ///< Samples that follow.
        int16_t level;  ///< Received: dBm.
        uint16_t reserved2;
    };

    enum class Type : uint8_t {
        BASEBAND = 1, ///< Samples.
        END = 2,      ///< The transmission ends after what was sent.
        ABORT = 3,    ///< It ends now.
    };

    void readBlocks();
    bool readAll(void *data, const size_t len);
    bool writeMessage(const Type type, const int16_t *samples,
                      const size_t count);

    static constexpr uint32_t AHEAD_MS = 120; ///< Sent before its time.
    static constexpr uint32_t DELAY_MS = 120; ///< The channel's own delay.
    static constexpr size_t FIFO_SIZE = RX_RATE / 2;
    static constexpr size_t MAX_BLOCK = 4096;

    std::array<int16_t, FIFO_SIZE> fifo;
    size_t fifoRead;
    size_t fifoCount;
    uint64_t clockMs;   ///< Time of the channel.
    uint64_t txStartMs; ///< When the transmission began, channel time.
    uint64_t txSamples; ///< Sent in this transmission.
    int fd;
    int16_t rxLevel;
    bool running;
    mutable std::mutex mutex;
    std::condition_variable news;
    std::thread reader;
};

#endif // AIR_LINK_H
