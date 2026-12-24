/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SYMBOL_STREAM_H
#define SYMBOL_STREAM_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include <cstddef>
#include <cstdint>
#include <memory>

/**
 * Output stream of 4FSK symbols at 4800 symbols/s, one symbol per sample
 * (-3, -1, +1, +3; 0 is idle), for radios whose own modem shapes and
 * modulates them. Symbols are written in any number; the stream is sent in
 * halves of CONFIG_SYMBOL_TX_HALF symbols, a size the target sets to fit
 * its modem. The stream starts once both halves are filled, so that the
 * modem sends no idle half before the first symbols.
 */
class SymbolStream
{
public:
    /**
     * Constructor.
     */
    SymbolStream();

    /**
     * Destructor.
     */
    ~SymbolStream();

    /**
     * Allocate the buffer.
     */
    void init();

    /**
     * Stop a running stream at once and free the buffer.
     */
    void terminate();

    /**
     * Open the path towards the transmitter.
     *
     * @return true if the path is open.
     */
    bool start();

    /**
     * Add symbols to the stream, waiting for the modem whenever a half is
     * full and the other one not yet sent.
     *
     * @param symbols: symbols to send.
     * @param count: number of symbols.
     */
    void write(const int8_t *symbols, const size_t count);

    /**
     * Pad the last half with idle symbols, send it and close the path.
     * Returns once the modem has sent the last symbol.
     */
    void stop();

private:
    /**
     * A half is full: move to the other one, starting the stream or
     * waiting for the modem.
     */
    void nextHalf();

    /**
     * Start the stream, both halves filled, or close the path on failure.
     *
     * @return true if the stream started.
     */
    bool startStream();

    /**
     * Close the path and forget the stream.
     */
    void release();

    std::unique_ptr<stream_sample_t[]> buffer; ///< Both halves.
    stream_sample_t *idle;                     ///< Half being filled.
    size_t fill;                               ///< Symbols in idle.
    streamId outStream;                        ///< Output stream.
    pathId outPath;                            ///< Output path.
    bool pathOpen;                             ///< start() succeeded.
    bool streaming;                            ///< Stream started.
};

#endif // SYMBOL_STREAM_H
