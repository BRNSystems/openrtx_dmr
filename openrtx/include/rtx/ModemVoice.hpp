/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MODEM_VOICE_H
#define MODEM_VOICE_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/vocoder.h"
#include <cstddef>
#include <cstdint>

/**
 * Voice of the modes with a software modem and an MBE vocoder: the DMR codec
 * thread (core/dmr_codec.h) between the speaker or the microphone and the
 * frames of the mode.
 */
class ModemVoice
{
public:
    /**
     * Constructor.
     */
    ModemVoice();

    /**
     * Destructor.
     */
    ~ModemVoice();

    /**
     * Take the codec.
     *
     * @param ops: vocoder of the mode.
     */
    void enable(const struct vocoder_ops &ops);

    /**
     * Stop everything and release the codec.
     */
    void disable();

    /**
     * @return true if the vocoder is there.
     */
    bool isAvailable() const;

    /**
     * Play a received frame. Without the speaker it is dropped.
     *
     * @param frame: encoded voice.
     */
    void play(const uint8_t *frame);

    /**
     * @return true once all received frames have been played.
     */
    bool isPlayed() const;

    /**
     * Stop playing and release the speaker.
     */
    void stopPlaying();

    /**
     * Start encoding the microphone.
     *
     * @return false if it cannot.
     */
    bool startEncoding();

    /**
     * Wait for a frame of the encoder.
     *
     * @param frame: filled with the encoded voice.
     * @return false if the encoder stopped.
     */
    bool waitFrame(uint8_t *frame);

    /**
     * Stop encoding and release the microphone.
     */
    void stopEncoding();

    /**
     * The PTT of live speech: the key, or the PC's over the host link.
     */
    static bool livePtt();

private:
    pathId rxPath;  ///< Speaker, while playing.
    pathId txPath;  ///< Microphone, while encoding.
    bool available; ///< The vocoder is there.
};

#endif // MODEM_VOICE_H
