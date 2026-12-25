/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_SSTV_H
#define OPMODE_SSTV_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "OpMode.hpp"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "core/sstv_image.h"
#include "protocols/data/sstv.h"

#ifdef CONFIG_SSTV_RX
#include "protocols/SSTV/Decoder.hpp"
#include "protocols/SSTV/Discriminator.hpp"

#include <atomic>
#include <pthread.h>
#endif

#include <memory>

class OpMode_SSTV : public OpMode
{
public:
    OpMode_SSTV();
    ~OpMode_SSTV() override;

    void enable() override;
    void disable() override;
    void update(rtxStatus_t *const status, const bool newCfg) override;

    opmode getID() override
    {
        return OPMODE_SSTV;
    }

private:
    bool startTx(const bool picture);
    void updateTx(rtxStatus_t *const status);
    void stopTx();
    void finishTx(rtxStatus_t *const status);
#ifdef CONFIG_SSTV_RX
    bool startRx();
    void stopRx();
    void releaseRx();
    void receive();
    void decode(const int16_t frequency);
    void reportHeader();
    bool squelchOpen(const rtxStatus_t *const status);
    void updateSpeaker(const bool open);
    static void *rxThreadFunc(void *arg);
    static void storeRow(void *ctx, uint16_t row, const uint8_t *rgb,
                         size_t width);
#endif

    static constexpr size_t TX_BLOCK_SAMPLES = 960U;
    static constexpr size_t TX_BUFFER_SAMPLES = 2U * TX_BLOCK_SAMPLES;
    static constexpr uint32_t TX_SAMPLE_RATE = 48000U;
#ifdef CONFIG_SSTV_RX
    static constexpr size_t RX_BLOCK_SAMPLES = 480U;
    static constexpr size_t RX_STACK_SIZE = 2048U; ///< 1024 was all used.
#endif

    struct sstv_encoder encoder;
    struct sstvImage image; ///< Picture sent for the messenger, or none.
    std::unique_ptr<stream_sample_t[]> sampleBuffer;
    streamId txStream;
    pathId txPath;
    uint8_t flushBlocks;
    bool txRunning;
    bool encoderFinished;
    bool waitPttRelease;
    bool messengerTx; ///< The send was requested: report its end.
#ifdef CONFIG_SSTV_RX
    std::unique_ptr<SSTV::Discriminator> discriminator;
    std::unique_ptr<SSTV::Decoder> decoder;
    std::unique_ptr<stream_sample_t[]> rxBuffer;
    pthread_t rxThread;
    pathId rxPath;
    pathId speakerPath;       ///< RX audio to the speaker, -1 when closed.
    uint16_t visSeen;         ///< VIS headers already reported.
    bool rxRunning;           ///< Decoder thread started, not joined.
    std::atomic_bool rxStop;  ///< Decoder thread asked to end.
    std::atomic_bool rxEnded; ///< Decoder thread ended by itself.
    bool rxPicture;           ///< A picture is being received.
    bool rfSqlOpen;           ///< RF squelch of the speaker, with hysteresis.
#endif
};

#endif // OPMODE_SSTV_H