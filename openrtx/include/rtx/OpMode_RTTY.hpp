/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_RTTY_H
#define OPMODE_RTTY_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "protocols/data/rtty.h"
#include "protocols/data/rtty_sms.h"
#include "OpMode.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>

/** Direct text RTTY transmission over the MCU-to-radio audio path. */
class OpMode_RTTY : public OpMode
{
public:
    /** Constructor. */
    OpMode_RTTY();

    /** Destructor. */
    ~OpMode_RTTY() override;

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_RTTY;
    }

private:
    /**
     * Start sending the RTTY mode's message, as set up in the settings, or
     * the messenger's text message.
     *
     * @param status: rtx status, its rttySmsSent counting an SMS sent.
     * @param messenger: send the messenger's message, state.messengerText.
     * @return true if the transmission started.
     */
    bool startTx(rtxStatus_t *const status, const bool messenger);
    void updateTx(rtxStatus_t *const status);
    void stopTx();
    void finishTx(rtxStatus_t *const status);
#ifdef CONFIG_DATA_RX
    bool startRx();
    void updateRx(rtxStatus_t *const status);
    void stopRx();
#endif

    static constexpr size_t TX_BLOCK_SAMPLES = 960U;
    static constexpr size_t TX_BUFFER_SAMPLES = 2U * TX_BLOCK_SAMPLES;

    struct rtty_encoder encoder;
    char smsFrame[RTTY_SMS_FRAME_SIZE + 1U];
    std::unique_ptr<stream_sample_t[]> sampleBuffer;
    streamId txStream;
    pathId txPath;
    uint8_t flushBlocks;
    bool txRunning;
    bool messengerTx;
    bool encoderFinished;
    bool waitPttRelease;
#ifdef CONFIG_DATA_RX
    std::unique_ptr<stream_sample_t[]> rxBuffer;
    struct rtty_decoder decoder;
    streamId rxStream;
    pathId rxPath;
#endif
};

#endif // OPMODE_RTTY_H